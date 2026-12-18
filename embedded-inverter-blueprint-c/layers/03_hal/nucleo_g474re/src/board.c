/**
 * @file board.c
 * @brief [HAL 層] NUCLEO-G474RE のボードの実装（board.h を参照）
 */
#include "board.h"

#include "stm32_registers.h"

#define RX_BUFFER_SIZE 256U /**< 受信バッファの大きさ [byte]（2 のべき乗） */
#define MODE_OUTPUT    1U   /**< GPIO のモード: 出力 */
#define MODE_AF        2U   /**< GPIO のモード: 周辺回路 */
#define MODE_ANALOG    3U   /**< GPIO のモード: アナログ */

static volatile uint8_t g_rx[RX_BUFFER_SIZE]; /**< 受信バッファ */
static volatile uint32_t g_rx_head; /**< 書き込み位置（受信割り込みだけが進める） */
static volatile uint32_t g_rx_tail; /**< 読み出し位置（メイン処理だけが進める） */

/**
 * @brief レジスタのビットを 0 にする（ほかのビットは変えない）
 * @param reg  レジスタ
 * @param mask 0 にするビット
 */
static void board_clear_bits(volatile uint32_t *reg, uint32_t mask)
{
    *reg &= ~mask;
}

/**
 * @brief クロックを HSI16 → PLL で 170 MHz にする
 *
 * 150 MHz を超えるには、電圧レンジ 1 のブーストモードとフラッシュの 4 ウェイトが要る。
 * 急に速くしないよう、AHB を 1 µs 以上 1/2 にしてから 1/1 に戻す（RM0440 の手順）。
 */
static void clock_init(void)
{
    volatile uint32_t wait;

    RCC->APB1ENR1 |= RCC_APB1ENR1_PWREN;
    (void)RCC->APB1ENR1; /* クロックが届くまで待つ */
    board_clear_bits(&PWR->CR5, PWR_CR5_R1MODE);

    FLASH->ACR = FLASH_ACR_LATENCY_4WS | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    while ((FLASH->ACR & FLASH_ACR_LATENCY) != FLASH_ACR_LATENCY_4WS) {
    }

    /* 16 MHz ÷ 4 × 85 ÷ 2 = 170 MHz */
    RCC->PLLCFGR = RCC_PLLCFGR_PLLSRC_HSI | ((uint32_t)3U << RCC_PLLCFGR_PLLM_Pos) |
                   ((uint32_t)85U << RCC_PLLCFGR_PLLN_Pos) | RCC_PLLCFGR_PLLREN;
    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0U) {
    }

    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_HPRE | RCC_CFGR_SW)) | RCC_CFGR_HPRE_DIV2 | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {
    }
    for (wait = 0U; wait < 100U; wait++) { /* 85 MHz で 1 µs 以上 */
    }
    board_clear_bits(&RCC->CFGR, RCC_CFGR_HPRE);
}

/**
 * @brief 1 本のピンのモードと周辺回路の番号を設定する
 * @param port ポート
 * @param pin  ピンの番号
 * @param mode モード
 * @param af   周辺回路の番号（MODE_AF のときだけ使う）
 */
static void pin_init(GPIO_TypeDef *port, uint32_t pin, uint32_t mode, uint32_t af)
{
    const uint32_t af_shift = 4U * (pin % 8U);
    const uint32_t mode_shift = 2U * pin;

    port->AFR[pin / 8U] = (port->AFR[pin / 8U] & ~(0xFUL << af_shift)) | (af << af_shift);
    port->MODER = (port->MODER & ~(3UL << mode_shift)) | (mode << mode_shift);
}

/** @brief LPUART1 を 115200 bps・8N1 にし、受信割り込みを許可する */
static void uart_init(void)
{
    LPUART1->BRR = (uint32_t)((256ULL * BOARD_CLOCK_HZ) / BOARD_UART_BPS);
    LPUART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE;
    NVIC_SetPriority(LPUART1_IRQn, 14U);
    NVIC_EnableIRQ(LPUART1_IRQn);
}

/** @brief UART の受信割り込み（バッファがいっぱいなら捨てる） */
void LPUART1_IRQHandler(void);
void LPUART1_IRQHandler(void)
{
    if ((LPUART1->ISR & USART_ISR_RXNE) != 0U) {
        const uint8_t byte = (uint8_t)LPUART1->RDR;
        const uint32_t head = g_rx_head;

        if ((head - g_rx_tail) < RX_BUFFER_SIZE) {
            g_rx[head % RX_BUFFER_SIZE] = byte;
            g_rx_head = head + 1U;
        }
    }
    LPUART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
}

void board_init(void)
{
    clock_init();

    /* デバッガで止めたときは TIM1 も止め、PWM の出力をオフにする */
    DBGMCU->APB2FZ |= DBGMCU_APB2FZ_DBG_TIM1_STOP;

    RCC->AHB2ENR |= RCC_AHB2ENR_GPIOAEN | RCC_AHB2ENR_GPIOBEN | RCC_AHB2ENR_ADC12EN;
    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    RCC->APB1ENR2 |= RCC_APB1ENR2_LPUART1EN;
    (void)RCC->APB1ENR2;

    pin_init(GPIOA, 0U, MODE_ANALOG, 0U);
    pin_init(GPIOA, 1U, MODE_ANALOG, 0U);
    pin_init(GPIOA, 2U, MODE_AF, 12U);
    pin_init(GPIOA, 3U, MODE_AF, 12U);
    pin_init(GPIOA, 5U, MODE_OUTPUT, 0U);
    pin_init(GPIOA, 8U, MODE_AF, 6U);
    pin_init(GPIOA, 9U, MODE_AF, 6U);
    pin_init(GPIOA, 10U, MODE_AF, 6U);
    /* ブレーキ入力は、配線が外れたら Low（遮断）になるようにプルダウンする */
    GPIOB->PUPDR = (GPIOB->PUPDR & ~GPIO_PUPDR_PUPD12) | GPIO_PUPDR_PUPD12_1;
    pin_init(GPIOB, 12U, MODE_AF, 6U);
    pin_init(GPIOB, 13U, MODE_AF, 6U);
    pin_init(GPIOB, 14U, MODE_AF, 6U);
    pin_init(GPIOB, 15U, MODE_AF, 4U); /* W 相の下アームだけ番号が違う */

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    uart_init();
}

bool board_inverter_init(Stm32Inverter *inv, const Stm32InverterConfig *cfg)
{
    const Stm32InverterPort port = {TIM1, ADC1, ADC12_COMMON, board_delay_us};

    return stm32_inverter_init(inv, &port, cfg);
}

void board_start_interrupts(uint32_t control_hz)
{
    NVIC_SetPriority(TIM1_UP_TIM16_IRQn, 1U);
    NVIC_EnableIRQ(TIM1_UP_TIM16_IRQn);
    (void)SysTick_Config(BOARD_CLOCK_HZ / control_hz); /* 優先度は最低になる */
}

void board_wait_for_interrupt(void)
{
    __WFI();
}

void board_force_pwm_off(void)
{
    const uint32_t moe = TIM_BDTR_MOE;

    TIM1->BDTR &= ~moe; /* 端子をオフのレベルに保つ設定（OSSI・OSSR）は残す */
}

unsigned int board_irq_lock(void)
{
    const unsigned int saved = __get_PRIMASK();

    __disable_irq();
    return saved;
}

void board_irq_unlock(unsigned int saved)
{
    __set_PRIMASK(saved);
}

unsigned int board_cycle_count(void)
{
    return DWT->CYCCNT;
}

void board_delay_us(uint32_t us)
{
    const uint32_t start = DWT->CYCCNT;
    const uint32_t cycles = us * (BOARD_CLOCK_HZ / 1000000U);

    while ((DWT->CYCCNT - start) < cycles) {
    }
}

void board_led_set(bool on)
{
    GPIOA->BSRR = on ? GPIO_BSRR_BS5 : GPIO_BSRR_BR5;
}

void board_uart_write(const char *text)
{
    const char *p;

    for (p = text; *p != '\0'; p++) {
        while ((LPUART1->ISR & USART_ISR_TXE) == 0U) {
        }
        LPUART1->TDR = (uint8_t)*p;
    }
}

bool board_uart_read_line(char *line, size_t size)
{
    static size_t length; /* 読みかけの行の長さ */
    static bool too_long; /* 読みかけの行が大きさを超えたか */

    while (g_rx_tail != g_rx_head) {
        const char c = (char)g_rx[g_rx_tail % RX_BUFFER_SIZE];

        g_rx_tail++;
        if ((c == '\r') || (c == '\n')) {
            if (too_long) {
                line[0] = '?';
                length = 1U;
            }
            line[length] = '\0';
            length = 0U;
            too_long = false;
            return true;
        }
        if ((length + 1U) < size) {
            line[length] = c;
            length++;
        } else {
            too_long = true;
        }
    }
    return false;
}
