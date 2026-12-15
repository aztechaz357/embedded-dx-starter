// STM32G4 のクロック制御（RCC）のうち、ファームウェアが使う範囲
//
// 発振器と PLL の準備完了ビットを返し、設定からシステムクロックを計算する。
// 周辺回路へのクロック供給（ENR）も持ち、TIM1・ADC のモデルが供給の有無を確かめるのに使う。
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.VirtualBoard
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class Stm32G4Rcc : IDoubleWordPeripheral, IKnownSize
    {
        public Stm32G4Rcc(IMachine machine)
        {
            Reset();
        }

        public void Reset()
        {
            Array.Clear(registers, 0, registers.Length);
            registers[CR / 4] = 0x500;       // HSI16 が動作中
            registers[CFGR / 4] = 0x5;       // SW = SWS = HSI16
            registers[PLLCFGR / 4] = 0x1000;
        }

        public uint ReadDoubleWord(long offset)
        {
            var value = registers[offset / 4];
            switch(offset)
            {
            case CR:
                value = CopyBit(value, 8, 10);   // HSION → HSIRDY
                value = CopyBit(value, 16, 17);  // HSEON → HSERDY
                value = CopyBit(value, 24, 25);  // PLLON → PLLRDY
                break;
            case CFGR:
                value = (value & ~0xCu) | ((value & 0x3) << 2); // SW → SWS
                break;
            }
            return value;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset == CFGR && (value & 0x3) == 3 && (registers[CR / 4] & (1u << 24)) == 0)
            {
                this.Log(LogLevel.Error, "PLL が止まっているのに、システムクロックに選ばれた");
                return;
            }
            registers[offset / 4] = value;
        }

        public bool IsEnabled(long offset, int bit)
        {
            return (registers[offset / 4] & (1u << bit)) != 0;
        }

        // AHB・APB のクロック [Hz]（APB の分周は使わない前提。TIM1 と ADC の元になる）
        public uint BusClockHz
        {
            get
            {
                uint source;
                switch(registers[CFGR / 4] & 0x3)
                {
                case 1:
                    source = HsiHz;
                    break;
                case 2:
                    source = HseHz;
                    break;
                case 3:
                    source = PllHz;
                    break;
                default:
                    return 0;
                }
                var hpre = (int)((registers[CFGR / 4] >> 4) & 0xF);
                return (hpre < 8) ? source : source >> AhbShift[hpre - 8];
            }
        }

        public long Size => 0x400;

        private uint PllHz
        {
            get
            {
                var cfg = registers[PLLCFGR / 4];
                var input = ((cfg & 0x3) == 2) ? HsiHz : ((cfg & 0x3) == 3) ? HseHz : 0u;
                if((cfg & (1u << 24)) == 0)
                {
                    return 0; // PLLR の出力が止まっている
                }
                var m = ((cfg >> 4) & 0xF) + 1;
                var n = (cfg >> 8) & 0x7F;
                var r = (((cfg >> 25) & 0x3) + 1) * 2;
                return input / m * n / r;
            }
        }

        private static uint CopyBit(uint value, int from, int to)
        {
            return (value & ~(1u << to)) | (((value >> from) & 1u) << to);
        }

        private readonly uint[] registers = new uint[0x400 / 4];

        private const long CR = 0x00;
        private const long CFGR = 0x08;
        private const long PLLCFGR = 0x0C;
        private const uint HsiHz = 16000000;
        private const uint HseHz = 24000000; // NUCLEO-G474RE の水晶
        private static readonly int[] AhbShift = { 1, 2, 3, 4, 6, 7, 8, 9 };
    }
}
