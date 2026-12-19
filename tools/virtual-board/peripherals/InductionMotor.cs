// 仮想モータ: 三相誘導電動機（かご形・4 極）と、インバータの主回路・電流センサ
//
// 静止座標系（αβ）の T 形等価回路を、PWM のキャリア 1 周期ごとの平均電圧で解く。
// 定数は 200 V 級・0.75 kW 程度を想定した値で、特定の製品のものではない。
// 負荷トルク・外乱（ノイズ・センサのずれ・直流電圧）・故障は、動かしながら窓口（MotorConsole.cs）からも変えられる。窓口は、Renode からは UART に見える。
// 基板の過電流検出回路（比較器）も持ち、相電流が TripLevel を超えている間、遮断信号を Low にする。
//   無負荷 約 1500 rpm、負荷 5 N·m で 約 1420 rpm・5 A、20 N·m では回れずに止まり 20 A を超える
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.VirtualBoard
{
    public class InductionMotor : IUART
    {
        public InductionMotor(double dcBusVoltage = 320)
        {
            ratedDcBusVoltage = dcBusVoltage;
            Console = new MotorConsole(b => CharReceived?.Invoke(b), () => Now - resetAt);
            Console.Add("load_nm", "N·m", 0, MaxLoadTorque, () => LoadTorque, v => LoadTorque = v);
            Console.Add("noise_a", "A", 0, MaxNoise, () => SensorNoise, v => SensorNoise = v);
            Console.Add("offset_a", "A", -MaxSensorOffset, MaxSensorOffset, () => SensorOffsetU, v => SensorOffsetU = v);
            Console.Add("dc_v", "V", 0, MaxDcBusVoltage, () => DcBusVoltage, v => DcBusVoltage = v);
            Console.AddFault("locked", () => Locked, v => Locked = v);
            Console.AddFault("shorted", () => Shorted, v => Shorted = v);
            Console.AddFault("trip_wire_off", () => !TripWireConnected, v => TripWireConnected = !v);
            Reset();
        }

        public void Reset()
        {
            resetAt = Now; // ファームウェアの時刻も、リセットで 0 に戻る
            Console.Reset();
            DcBusVoltage = ratedDcBusVoltage;
            SensorNoise = 0;
            random = new Random(NoiseSeed); // 毎回同じノイズにする
            LoadTorque = 0;
            Locked = false;
            SensorOffsetU = 0;
            OvercurrentLevel = 15;
            TripLevel = 25;
            TripWireConnected = true;
            Shorted = false;
            shortCurrent = 0;
            iA = iB = fluxA = fluxB = speed = 0;
            ClearRecord();
        }

        // キャリア 1 周期分を進める。duty は上アームのオン比率（U・V・W）、gateOn が false なら全アームがオフ。
        // 遮断信号が Low の間は onTrip を呼び、true が返ったら（マイコンが遮断したら）その場で全アームをオフにする
        public void Step(double seconds, double dutyU, double dutyV, double dutyW, bool gateOn, Func<bool> onTrip)
        {
            Console.Tick(seconds);
            var dt = seconds / SubSteps;
            for(var i = 0; i < SubSteps; i++)
            {
                double vU, vV, vW;
                if(gateOn)
                {
                    vU = dutyU * DcBusVoltage;
                    vV = dutyV * DcBusVoltage;
                    vW = dutyW * DcBusVoltage;
                }
                else
                {
                    // 全アームがオフ: 残った電流はダイオードを通って直流側へ戻り、すぐに 0 A になる
                    vU = Freewheel(WindingU);
                    vV = Freewheel(WindingV);
                    vW = Freewheel(CurrentW);
                }
                var vA = (2 * vU - vV - vW) / 3;
                var vB = (vV - vW) / Math.Sqrt(3);
                Integrate(dt, vA, vB, gateOn);
                IntegrateShort(dt, dutyU, dutyV, gateOn);
                Record(dt, gateOn);
                if(TripSignalLow && onTrip())
                {
                    gateOn = false;
                }
                if(gateOn)
                {
                    PeakLineVoltage = Math.Max(PeakLineVoltage, Math.Abs(vU - vV));
                }
            }
            if(gateOn && !GateOn)
            {
                GateOnCount++;
            }
            GateOn = gateOn;
        }

        // 電流センサの出力を 12 ビットの AD 変換値で返す（0.02 A/カウント、0 A で 2048）。phase は 0: U、1: V
        public uint SampleCurrent(int phase)
        {
            var current = (phase == 0) ? CurrentU + SensorOffsetU : CurrentV;
            if(SensorNoise > 0)
            {
                current += SensorNoise * (2 * random.NextDouble() - 1);
            }
            return (uint)Math.Max(0, Math.Min(4095, Math.Round(2048 + current / AmperePerCount)));
        }

        public void ClearRecord()
        {
            PeakCurrent = 0;
            PeakLineVoltage = 0;
            OvercurrentToShutdownMs = -1;
            overcurrentSeconds = -1;
            GateOn = false;
            GateOnCount = 0;
        }

        // ---- 条件を外から変える窓口 ----
        public MotorConsole Console { get; }

        public event Action<byte> CharReceived;
        public uint BaudRate => 115200;
        public Bits StopBits => Bits.One;
        public Parity ParityBit => Parity.None;

        public void WriteChar(byte value)
        {
            Console.Receive(value);
        }

        private double Now
        {
            get
            {
                IMachine machine;
                return this.TryGetMachine(out machine) ? machine.ElapsedVirtualTime.TimeElapsed.TotalSeconds : 0;
            }
        }

        // ---- 試験から変える条件 ----
        public double DcBusVoltage { get; set; }     // 直流電圧 [V]
        public double LoadTorque { get; set; }       // 負荷トルク [N·m]
        public bool Locked { get; set; }             // true: 軸を固定する
        public double SensorOffsetU { get; set; }    // U 相の電流センサのずれ [A]
        public double SensorNoise { get; set; }      // 電流センサのノイズの大きさ [A]（±この値の範囲で、変換のたびに変わる）
        public double OvercurrentLevel { get; set; } // 遮断までの時間を測り始める電流 [A]

        public bool Shorted { get; set; }            // true: モータの端子で U 相と V 相が短絡する
        public double TripLevel { get; set; }        // 過電流検出回路が遮断信号を出す電流 [A]
        public bool TripWireConnected { get; set; }  // false: 遮断信号の配線が外れている

        // ---- 観測値 ----
        // 過電流検出回路の出力（Low で遮断）
        public bool TripSignalLow => TripWireConnected &&
            Math.Max(Math.Abs(CurrentU), Math.Max(Math.Abs(CurrentV), Math.Abs(CurrentW))) > TripLevel;
        public double SpeedRpm => speed * 60 / (2 * Math.PI);
        public double CurrentU => WindingU + shortCurrent;
        public double CurrentV => WindingV - shortCurrent;
        public double CurrentW => -0.5 * iA - Math.Sqrt(3) / 2 * iB;
        public double CurrentAmplitude => Math.Max(Math.Sqrt(iA * iA + iB * iB), Math.Abs(shortCurrent));
        public double PeakCurrent { get; private set; }              // 相電流の最大 [A]
        public double PeakLineVoltage { get; private set; }          // 線間電圧（キャリア 1 周期の平均）の最大 [V]
        public double OvercurrentToShutdownMs { get; private set; }  // 過電流からゲート遮断までの時間 [ms]（未発生は -1）
        public bool GateOn { get; private set; }
        public double GateOnCount { get; private set; }              // ゲートがオフからオンになった回数

        // 巻線だけの電流（短絡電流を除く）
        private double WindingU => iA;
        private double WindingV => -0.5 * iA + Math.Sqrt(3) / 2 * iB;

        // U-V 間の短絡電流（配線の抵抗とインダクタンスだけで決まる）
        private void IntegrateShort(double dt, double dutyU, double dutyV, bool gateOn)
        {
            if(!Shorted)
            {
                shortCurrent = 0;
                return;
            }
            // 遮断した後は、ダイオードを通って直流側へ戻り、0 A で止まる
            var voltage = gateOn ? (dutyU - dutyV) * DcBusVoltage : -Math.Sign(shortCurrent) * DcBusVoltage;
            var next = shortCurrent + dt * (voltage - ShortResistance * shortCurrent) / ShortInductance;
            shortCurrent = (!gateOn && next * shortCurrent <= 0) ? 0 : next;
        }

        private double Freewheel(double current)
        {
            return (current > 0) ? 0 : (current < 0) ? DcBusVoltage : DcBusVoltage / 2;
        }

        private void Integrate(double dt, double vA, double vB, bool gateOn)
        {
            var electrical = PolePairs * speed;
            var dFluxA = -Rr / Lr * fluxA - electrical * fluxB + Rr * Lm / Lr * iA;
            var dFluxB = -Rr / Lr * fluxB + electrical * fluxA + Rr * Lm / Lr * iB;
            var newA = iA + dt * (vA - Rs * iA - Lm / Lr * dFluxA) / (Leakage * Ls);
            var newB = iB + dt * (vB - Rs * iB - Lm / Lr * dFluxB) / (Leakage * Ls);
            if(!gateOn && newA * iA + newB * iB <= 0)
            {
                newA = newB = 0; // ダイオードは逆向きに流さない
            }
            iA = newA;
            iB = newB;
            fluxA += dt * dFluxA;
            fluxB += dt * dFluxB;

            var torque = 1.5 * PolePairs * Lm / Lr * (fluxA * iB - fluxB * iA);
            // 負荷は回転を妨げる向きに働く。止まっているときは、負荷を超えるトルクが出るまで動かない
            var driving = torque - Friction * speed;
            if(Math.Abs(speed) < 0.01 && Math.Abs(driving) <= LoadTorque)
            {
                speed = 0;
            }
            else
            {
                var direction = (Math.Abs(speed) < 0.01) ? Math.Sign(driving) : Math.Sign(speed);
                var next = speed + dt * (driving - direction * LoadTorque) / Inertia;
                speed = (LoadTorque > 0 && next * speed < 0) ? 0 : next;
            }
            if(Locked)
            {
                speed = 0;
            }
        }

        private void Record(double seconds, bool gateOn)
        {
            var current = Math.Max(Math.Abs(CurrentU), Math.Max(Math.Abs(CurrentV), Math.Abs(CurrentW)));
            PeakCurrent = Math.Max(PeakCurrent, current);
            if(gateOn && overcurrentSeconds < 0 && current > OvercurrentLevel)
            {
                overcurrentSeconds = 0;
            }
            else if(overcurrentSeconds >= 0 && OvercurrentToShutdownMs < 0)
            {
                overcurrentSeconds += seconds;
                if(!gateOn)
                {
                    OvercurrentToShutdownMs = overcurrentSeconds * 1000;
                }
            }
        }

        private double iA, iB;         // 固定子電流 [A]
        private double fluxA, fluxB;   // 回転子の鎖交磁束 [Wb]
        private double speed;          // 回転速度（機械角）[rad/s]
        private double shortCurrent;   // U-V 間の短絡電流 [A]
        private double overcurrentSeconds;
        private double resetAt;        // 最後にリセットした時刻 [s]
        private readonly double ratedDcBusVoltage; // 起動したときの直流電圧 [V]
        private Random random;

        private const double MaxLoadTorque = 30; // 窓口から変えられる負荷トルクの上限 [N·m]
        private const double MaxNoise = 20;       // 同じく、ノイズの大きさ [A]
        private const double MaxSensorOffset = 20; // 同じく、センサのずれ [A]
        private const double MaxDcBusVoltage = 400; // 同じく、直流電圧 [V]
        private const int NoiseSeed = 1;

        private const int SubSteps = 20;
        private const double ShortResistance = 0.1;    // 短絡した経路の抵抗 [Ω]
        private const double ShortInductance = 100e-6; // 短絡した経路のインダクタンス [H]
        private const double AmperePerCount = 0.02;
        private const int PolePairs = 2;
        private const double Rs = 2.7;         // 固定子の抵抗 [Ω]
        private const double Rr = 2.1;         // 回転子の抵抗 [Ω]
        private const double Ls = 0.152;       // 固定子の自己インダクタンス [H]
        private const double Lr = 0.152;       // 回転子の自己インダクタンス [H]
        private const double Lm = 0.143;       // 相互インダクタンス [H]
        private const double Inertia = 0.01;   // 慣性モーメント [kg·m²]
        private const double Friction = 0.001; // 粘性摩擦 [N·m·s]
        private const double Leakage = 1 - Lm * Lm / (Ls * Lr);
    }
}
