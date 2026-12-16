// STM32G4 の TIM1 のうち、三相インバータの PWM に使う範囲
//
// 更新イベントごとに、(1) 終わった周期のデューティ比でモータを進め、(2) 書き込まれたデューティ比を次の周期に反映し、
// (3) ADC に変換開始を伝え（TRGO）、(4) 更新割り込みを要求する。
// ブレーキ入力（PB12）が Low になったら、その場で MOE を 0 にして BIF を立てる。1 パルスごとの波形とデッドタイム中の電圧は扱わない。
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.VirtualBoard
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class Stm32G4Tim1 : NullRegistrationPointPeripheralContainer<InductionMotor>, IDoubleWordPeripheral, IKnownSize
    {
        public Stm32G4Tim1(IMachine machine, Stm32G4Rcc rcc, Stm32G4Adc adc) : base(machine)
        {
            this.machine = machine;
            this.rcc = rcc;
            this.adc = adc;
            UpdateInterrupt = new GPIO();
            timer = new LimitTimer(machine.ClockSource, 1000000, this, "update", 1000, Direction.Ascending,
                workMode: WorkMode.Periodic, eventEnabled: true);
            timer.LimitReached += OnPeriodEnd;
            Reset();
        }

        public override void Reset()
        {
            timer.Reset();
            timer.EventEnabled = true;
            Array.Clear(registers, 0, registers.Length);
            registers[ARR / 4] = 0xFFFF;
            Array.Clear(activeDuty, 0, activeDuty.Length);
            UpdateInterrupt.Unset();
            CarrierHz = 0;
            problem = null;
        }

        public uint ReadDoubleWord(long offset)
        {
            return Clocked ? registers[offset / 4] : 0;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(!Clocked)
            {
                this.Log(LogLevel.Error, "TIM1 のクロックが供給されていない（書き込みを無視）");
                return;
            }
            switch(offset)
            {
            case SR:
                registers[SR / 4] &= value; // 0 を書いたビットを消す
                UpdateBreak();              // 入力が Low の間は BIF が消えない
                break;
            case EGR:
                if((value & 1) != 0)
                {
                    Update();
                }
                break;
            case CR1:
                var wasRunning = (registers[CR1 / 4] & 1) != 0;
                registers[CR1 / 4] = value;
                if((value & 1) != 0 && !wasRunning)
                {
                    Start();
                }
                timer.Enabled = (value & 1) != 0;
                break;
            case BDTR:
                registers[BDTR / 4] = value;
                UpdateBreak(); // 入力が Low の間は MOE を 1 にできない
                break;
            default:
                registers[offset / 4] = value;
                break;
            }
            UpdateIrq();
        }

        public GPIO UpdateInterrupt { get; }

        public double CarrierHz { get; private set; } // 更新イベントの周波数 [Hz]
        public bool MainOutputEnabled => (registers[BDTR / 4] & MOE) != 0;
        public string OutputProblem => problem ?? "none"; // 出力が許可されたのにモータへ電圧が出ない理由

        public long Size => 0x400;

        private void Start()
        {
            var clock = rcc.BusClockHz;
            var center = ((registers[CR1 / 4] >> 5) & 0x3) != 0;
            var counts = (center ? (ulong)registers[ARR / 4] : (ulong)registers[ARR / 4] + 1) * (registers[RCR / 4] + 1);
            if(clock == 0 || counts == 0)
            {
                this.Log(LogLevel.Error, "TIM1 のクロックまたは周期が 0");
                return;
            }
            timer.Frequency = clock / (registers[PSC / 4] + 1);
            timer.Limit = counts;
            timer.ResetValue();
            CarrierHz = (double)timer.Frequency / counts;
        }

        private void OnPeriodEnd()
        {
            UpdateBreak();
            var gateOn = MainOutputEnabled;
            if(gateOn)
            {
                var reason = FindProblem();
                if(reason != problem && reason != null)
                {
                    this.Log(LogLevel.Error, "PWM がモータに出ない: {0}", reason);
                }
                problem = reason;
                gateOn = reason == null;
            }
            RegisteredPeripheral?.Step(1.0 / CarrierHz, activeDuty[0], activeDuty[1], activeDuty[2], gateOn, UpdateBreak);
            Update();
            UpdateIrq();
        }

        // 更新イベント: プリロードした値を反映し、変換開始を伝える
        private void Update()
        {
            var period = (double)Math.Max(1u, registers[ARR / 4]);
            for(var i = 0; i < 3; i++)
            {
                activeDuty[i] = Math.Min(1.0, registers[CCR1 / 4 + i] / period);
            }
            registers[SR / 4] |= UIF;
            if(((registers[CR2 / 4] >> 4) & 0x7) == 2)
            {
                adc.Trigger();
            }
        }

        // ブレーキ入力を調べ、Low なら遮断する。遮断していれば true を返す
        private bool UpdateBreak()
        {
            var bdtr = registers[BDTR / 4];
            if((bdtr & BKE) == 0 || (registers[AF1 / 4] & 1) == 0)
            {
                return false; // ブレーキ入力を使わない設定
            }
            var activeHigh = (bdtr & BKP) != 0;
            if(ReadBreakPin() == activeHigh)
            {
                registers[BDTR / 4] &= ~MOE;
                registers[SR / 4] |= BIF;
                return true;
            }
            return false;
        }

        // PB12 の電圧（true: High）。基板の過電流検出回路は、正常なら High、過電流なら Low を出す
        private bool ReadBreakPin()
        {
            var mode = (machine.SystemBus.ReadDoubleWord(GpioB + 0x00) >> 24) & 0x3;
            var function = (machine.SystemBus.ReadDoubleWord(GpioB + 0x24) >> 16) & 0xF;
            if(mode != 2 || function != 6)
            {
                return true; // ピンがタイマにつながっていない: 遮断信号が届かない
            }
            if(RegisteredPeripheral != null && RegisteredPeripheral.TripWireConnected)
            {
                return !RegisteredPeripheral.TripSignalLow;
            }
            var pull = (machine.SystemBus.ReadDoubleWord(GpioB + 0x0C) >> 24) & 0x3;
            return pull != 2; // 配線が外れている: プルダウンなら Low、そうでなければ遮断されない側とみなす
        }

        private string FindProblem()
        {
            // CH1〜3: PWM モード 1、CCxE と CCxNE、正論理
            var ccmr1 = registers[CCMR1 / 4];
            var ccmr2 = registers[CCMR2 / 4];
            if((ccmr1 & 0x7070) != 0x6060 || (ccmr2 & 0x70) != 0x60)
            {
                return "CH1-3 が PWM モード 1 でない";
            }
            if((registers[CCER / 4] & 0xFFF) != 0x555)
            {
                return "CH1-3 の上下アームの出力が有効でない、または論理が反対";
            }
            if((registers[BDTR / 4] & 0xFF) == 0)
            {
                return "デッドタイムが 0（上下アームが短絡する）";
            }
            foreach(var pin in Pins)
            {
                var port = pin.PortB ? GpioB : GpioA;
                var mode = (machine.SystemBus.ReadDoubleWord(port + 0x00) >> (2 * pin.Number)) & 0x3;
                var function = (machine.SystemBus.ReadDoubleWord(port + 0x24) >> (4 * (pin.Number - 8))) & 0xF;
                if(mode != 2 || function != pin.Function)
                {
                    return $"P{(pin.PortB ? 'B' : 'A')}{pin.Number} が TIM1 に設定されていない";
                }
            }
            return null;
        }

        private void UpdateIrq()
        {
            UpdateInterrupt.Set((registers[SR / 4] & registers[DIER / 4] & UIF) != 0);
        }

        private bool Clocked => rcc.IsEnabled(0x60, 11); // APB2ENR.TIM1EN

        private struct Pin
        {
            public bool PortB;
            public int Number;
            public uint Function;
        }

        private static readonly Pin[] Pins =
        {
            new Pin { PortB = false, Number = 8, Function = 6 },
            new Pin { PortB = false, Number = 9, Function = 6 },
            new Pin { PortB = false, Number = 10, Function = 6 },
            new Pin { PortB = true, Number = 13, Function = 6 },
            new Pin { PortB = true, Number = 14, Function = 6 },
            new Pin { PortB = true, Number = 15, Function = 4 },
        };

        private readonly uint[] registers = new uint[0x400 / 4];
        private readonly double[] activeDuty = new double[3];
        private readonly LimitTimer timer;
        private readonly IMachine machine;
        private readonly Stm32G4Rcc rcc;
        private readonly Stm32G4Adc adc;
        private string problem;

        private const long CR1 = 0x00;
        private const long CR2 = 0x04;
        private const long DIER = 0x0C;
        private const long SR = 0x10;
        private const long EGR = 0x14;
        private const long CCMR1 = 0x18;
        private const long CCMR2 = 0x1C;
        private const long CCER = 0x20;
        private const long PSC = 0x28;
        private const long ARR = 0x2C;
        private const long RCR = 0x30;
        private const long CCR1 = 0x34;
        private const long BDTR = 0x44;
        private const long AF1 = 0x60;
        private const uint UIF = 1;
        private const uint BIF = 1u << 7;
        private const uint BKE = 1u << 12;
        private const uint BKP = 1u << 13;
        private const uint MOE = 1u << 15;
        private const ulong GpioA = 0x48000000;
        private const ulong GpioB = 0x48000400;
    }
}
