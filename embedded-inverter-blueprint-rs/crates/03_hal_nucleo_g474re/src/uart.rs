//! LPUART1: ST-LINK の仮想 COM ポート（115200 bps・8N1。受信は割り込み、送信は待つ）

use core::cell::RefCell;
use core::fmt;

use critical_section::Mutex;
use inv_hardware_stm32::mcu::stm32::{lpuart1::RegisterBlock, LPUART1};

use crate::board::CLOCK_HZ;

/// 通信速度 \[bps\]
const BPS: u32 = 115_200;
/// 受信バッファの大きさ \[byte\]
const RX_SIZE: usize = 256;

/// 受信バッファ（リングバッファ）
struct RxBuffer {
    /// 中身
    bytes: [u8; RX_SIZE],
    /// 読み出し位置
    read: usize,
    /// 入っている数
    len: usize,
}

/// 受信割り込みとメイン処理で共有する受信バッファ
static RX: Mutex<RefCell<RxBuffer>> = Mutex::new(RefCell::new(RxBuffer {
    bytes: [0; RX_SIZE],
    read: 0,
    len: 0,
}));

/// LPUART1 のレジスタ
fn regs() -> &'static RegisterBlock {
    // SAFETY: 番地は固定で、いつでも有効。起動した後に使うのは、受信割り込みの RDR・ICR と、
    // 送信側の TDR だけで、読んで書き戻すレジスタはない
    #[allow(unsafe_code)]
    unsafe {
        &*LPUART1::ptr()
    }
}

/// 送信側（`start` でだけ作れる）
pub struct Uart(());

impl Uart {
    /// 115200 bps・8N1 にし、受信割り込みを要求するようにする
    ///
    /// Trace: SPEC-FW-002
    #[allow(clippy::cast_possible_truncation)]
    pub fn start(uart: LPUART1) -> Self {
        let divider = (256 * CLOCK_HZ as u64 / BPS as u64) as u32;
        // SAFETY: LPUART の BRR は 0x300 以上の 20 ビットの値（ここでは 377777）
        #[allow(unsafe_code)]
        uart.brr().write(|w| unsafe { w.bits(divider) });
        uart.cr1().write(|w| {
            w.ue()
                .set_bit()
                .te()
                .set_bit()
                .re()
                .set_bit()
                .rxneie()
                .set_bit()
        });
        Self(())
    }
}

impl fmt::Write for Uart {
    /// 送り終わるまで待つ（失敗しない）
    fn write_str(&mut self, text: &str) -> fmt::Result {
        for byte in text.bytes() {
            while regs().isr().read().txe().bit_is_clear() {}
            // SAFETY: 送信データには、どの値を書いてもよい
            #[allow(unsafe_code)]
            regs().tdr().write(|w| unsafe { w.bits(u32::from(byte)) });
        }
        Ok(())
    }
}

/// 受信割り込みの処理（バッファがいっぱいなら捨てる）
#[allow(clippy::cast_possible_truncation)]
pub fn on_receive() {
    if regs().isr().read().rxne().bit_is_set() {
        let byte = regs().rdr().read().bits() as u8;
        critical_section::with(|cs| {
            let rx = &mut *RX.borrow_ref_mut(cs);
            if rx.len < RX_SIZE {
                rx.bytes[(rx.read + rx.len) % RX_SIZE] = byte;
                rx.len += 1;
            }
        });
    }
    // 受信の失敗（あふれ・雑音・枠・パリティ）の記録を消し、次の受信を続ける
    regs().icr().write(|w| {
        w.orecf().clear_bit_by_one().fecf().clear_bit_by_one();
        w.ncf().clear_bit_by_one().pecf().clear_bit_by_one()
    });
}

/// 受け取った 1 byte を取り出す（待たない）
pub fn received() -> Option<u8> {
    critical_section::with(|cs| {
        let rx = &mut *RX.borrow_ref_mut(cs);
        if rx.len == 0 {
            return None;
        }
        let byte = rx.bytes[rx.read];
        rx.read = (rx.read + 1) % RX_SIZE;
        rx.len -= 1;
        Some(byte)
    })
}
