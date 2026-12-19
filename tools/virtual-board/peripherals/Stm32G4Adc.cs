// STM32G4 の ADC1 のうち、PWM に同期した注入変換に使う範囲
//
// TIM1 の更新イベント（TRGO）で、JSQR に並べたチャネルの電流をモータから読み、JDR に入れる。
// 起動の順序（電圧レギュレータ → 校正 → 有効化）を守らないと、実機と同じように応答しない。
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.VirtualBoard
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class Stm32G4Adc : IDoubleWordPeripheral, IKnownSize
    {
        public Stm32G4Adc(IMachine machine, Stm32G4Rcc rcc, InductionMotor motor)
        {
            this.machine = machine;
            this.rcc = rcc;
            this.motor = motor;
            motor.Console.AddFault("adc_stuck", () => Stuck, v => Stuck = v);
            Reset();
        }

        public void Reset()
        {
            Array.Clear(registers, 0, registers.Length);
            registers[CR / 4] = DEEPPWD;
            registers[CFGR / 4] = 0x80000000; // JQDIS
            calibrated = false;
            Stuck = false;
        }

        public uint ReadDoubleWord(long offset)
        {
            return Clocked ? registers[offset / 4] : 0;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(!Clocked)
            {
                this.Log(LogLevel.Error, "ADC のクロックが供給されていない（書き込みを無視）");
                return;
            }
            switch(offset)
            {
            case ISR:
                registers[ISR / 4] &= ~value; // 1 を書いたビットを消す
                break;
            case CR:
                WriteControl(value);
                break;
            default:
                registers[offset / 4] = value;
                break;
            }
        }

        // TIM1 の TRGO（更新イベント）
        public void Trigger()
        {
            var jsqr = registers[JSQR / 4];
            var external = ((jsqr >> 7) & 0x3) == 1 && ((jsqr >> 2) & 0x1F) == 0; // 立ち上がり・TIM1_TRGO
            if(!Clocked || Stuck || (registers[CR / 4] & JADSTART) == 0 || !external)
            {
                return;
            }
            var count = (int)(jsqr & 0x3) + 1;
            for(var i = 0; i < count; i++)
            {
                var channel = (int)((jsqr >> (9 + 6 * i)) & 0x1F);
                registers[JDR1 / 4 + i] = Sample(channel);
            }
            registers[ISR / 4] |= JEOC | JEOS;
        }

        public bool Stuck { get; set; } // true: 変換が終わらない故障を模擬する

        public long Size => 0x400;

        private uint Sample(int channel)
        {
            // 基板の配線: PA0 = ADC1_IN1 = U 相、PA1 = ADC1_IN2 = V 相
            if(channel != 1 && channel != 2)
            {
                this.Log(LogLevel.Error, "チャネル {0} には何もつながっていない", channel);
                return 0;
            }
            var mode = (machine.SystemBus.ReadDoubleWord(GpioA + Moder) >> (2 * (channel - 1))) & 0x3;
            if(mode != 3)
            {
                this.Log(LogLevel.Error, "PA{0} がアナログ入力に設定されていない", channel - 1);
                return 0;
            }
            return motor.SampleCurrent(channel - 1);
        }

        private void WriteControl(uint value)
        {
            var current = registers[CR / 4];
            // ADEN・JADSTART は 1 を書くと立ち、0 を書いても変わらない
            var next = (value & (ADVREGEN | DEEPPWD)) | (current & (ADEN | JADSTART));
            var regulatorOn = (current & ADVREGEN) != 0 && (current & DEEPPWD) == 0;

            if((value & ADCAL) != 0)
            {
                if(!regulatorOn || (current & ADEN) != 0)
                {
                    this.Log(LogLevel.Error, "電圧レギュレータが入っていない、または有効化の後に校正を始めた");
                    next |= ADCAL; // 終わらない
                }
                else if(Stuck)
                {
                    next |= ADCAL;
                }
                else
                {
                    calibrated = true;
                }
            }
            if((value & ADEN) != 0 && (current & ADEN) == 0)
            {
                if(!regulatorOn || !calibrated || ((registers[CCR / 4] >> 16) & 0x3) == 0)
                {
                    this.Log(LogLevel.Error, "校正またはクロックの設定をせずに ADC を有効にした");
                }
                else if(!Stuck)
                {
                    next |= ADEN;
                    registers[ISR / 4] |= ADRDY;
                }
            }
            if((value & JADSTART) != 0)
            {
                if((next & ADEN) == 0)
                {
                    this.Log(LogLevel.Error, "ADC が有効になる前に変換を始めた");
                }
                else
                {
                    next |= JADSTART;
                }
            }
            registers[CR / 4] = next;
        }

        private bool Clocked => rcc.IsEnabled(0x4C, 13); // AHB2ENR.ADC12EN

        private readonly uint[] registers = new uint[0x400 / 4];
        private readonly IMachine machine;
        private readonly Stm32G4Rcc rcc;
        private readonly InductionMotor motor;
        private bool calibrated;

        private const long ISR = 0x00;
        private const long CR = 0x08;
        private const long CFGR = 0x0C;
        private const long JSQR = 0x4C;
        private const long JDR1 = 0x80;
        private const long CCR = 0x308; // ADC12_COMMON
        private const uint ADRDY = 1u << 0;
        private const uint JEOC = 1u << 5;
        private const uint JEOS = 1u << 6;
        private const uint ADEN = 1u << 0;
        private const uint JADSTART = 1u << 3;
        private const uint ADVREGEN = 1u << 28;
        private const uint DEEPPWD = 1u << 29;
        private const uint ADCAL = 1u << 31;
        private const ulong GpioA = 0x48000000;
        private const ulong Moder = 0x0;
    }
}
