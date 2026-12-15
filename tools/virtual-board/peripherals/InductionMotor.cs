// 仮想モータ: 三相誘導電動機（かご形・4 極）と、インバータの主回路・電流センサ
//
// 静止座標系（αβ）の T 形等価回路を、PWM のキャリア 1 周期ごとの平均電圧で解く。
// 定数は 200 V 級・0.75 kW 程度を想定した値で、特定の製品のものではない。
//   無負荷 約 1500 rpm、負荷 5 N·m で 約 1420 rpm・5 A、20 N·m では回れずに止まり 20 A を超える
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals;

namespace Antmicro.Renode.Peripherals.VirtualBoard
{
    public class InductionMotor : IPeripheral
    {
        public InductionMotor(double dcBusVoltage = 320)
        {
            DcBusVoltage = dcBusVoltage;
            Reset();
        }

        public void Reset()
        {
            LoadTorque = 0;
            Locked = false;
            SensorOffsetU = 0;
            OvercurrentLevel = 15;
            iA = iB = fluxA = fluxB = speed = 0;
            ClearRecord();
        }

        // キャリア 1 周期分を進める。duty は上アームのオン比率（U・V・W）、gateOn が false なら全アームがオフ
        public void Step(double seconds, double dutyU, double dutyV, double dutyW, bool gateOn)
        {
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
                    vU = Freewheel(CurrentU);
                    vV = Freewheel(CurrentV);
                    vW = Freewheel(CurrentW);
                }
                var vA = (2 * vU - vV - vW) / 3;
                var vB = (vV - vW) / Math.Sqrt(3);
                Integrate(dt, vA, vB, gateOn);
                if(gateOn)
                {
                    LastLineVoltage = Math.Max(LastLineVoltage * (1 - dt * 5), Math.Abs(vU - vV));
                }
            }
            Record(seconds, gateOn);
        }

        // 電流センサの出力を 12 ビットの AD 変換値で返す（0.02 A/カウント、0 A で 2048）。phase は 0: U、1: V
        public uint SampleCurrent(int phase)
        {
            var current = (phase == 0) ? CurrentU + SensorOffsetU : CurrentV;
            return (uint)Math.Max(0, Math.Min(4095, Math.Round(2048 + current / AmperePerCount)));
        }

        public void ClearRecord()
        {
            PeakCurrent = 0;
            PeakLineVoltage = 0;
            LastLineVoltage = 0;
            OvercurrentToShutdownMs = -1;
            overcurrentSeconds = -1;
            GateOn = false;
        }

        // ---- 試験から変える条件 ----
        public double DcBusVoltage { get; set; }     // 直流電圧 [V]
        public double LoadTorque { get; set; }       // 負荷トルク [N·m]
        public bool Locked { get; set; }             // true: 軸を固定する
        public double SensorOffsetU { get; set; }    // U 相の電流センサのずれ [A]
        public double OvercurrentLevel { get; set; } // 遮断までの時間を測り始める電流 [A]

        // ---- 観測値 ----
        public double SpeedRpm => speed * 60 / (2 * Math.PI);
        public double CurrentU => iA;
        public double CurrentV => -0.5 * iA + Math.Sqrt(3) / 2 * iB;
        public double CurrentW => -0.5 * iA - Math.Sqrt(3) / 2 * iB;
        public double CurrentAmplitude => Math.Sqrt(iA * iA + iB * iB);
        public double PeakCurrent { get; private set; }              // 相電流の最大 [A]
        public double PeakLineVoltage { get; private set; }          // 線間電圧（キャリア 1 周期の平均）の最大 [V]
        public double OvercurrentToShutdownMs { get; private set; }  // 過電流からゲート遮断までの時間 [ms]（未発生は -1）
        public bool GateOn { get; private set; }
        private double LastLineVoltage { get; set; }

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
            PeakLineVoltage = Math.Max(PeakLineVoltage, LastLineVoltage);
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
            GateOn = gateOn;
        }

        private double iA, iB;         // 固定子電流 [A]
        private double fluxA, fluxB;   // 回転子の鎖交磁束 [Wb]
        private double speed;          // 回転速度（機械角）[rad/s]
        private double overcurrentSeconds;

        private const int SubSteps = 20;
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
