// 仮想モータの条件を、動かしながら外から変えるための窓口（1 行 1 指令の文字の通信）
//
// 受け付けるのは、ここに登録した条件の読み出しと変更だけ。Renode のモニタと違い、ほかの操作はできない。
// 返事は、調整用のファームウェアの設定値（SPEC-PARAM-001）と同じ形なので、波形表示ツールは同じ読み方ができる。
//   params             → # param <名前> <今の値> <最小> <最大> <単位> any、# end params
//   set <名前> <値>    → # ok set <名前> <値> <リセットからの時刻 s>、または # error set <名前> <理由>
//   set <名前> <値> for <秒> → 同じ返事。決めた時間の後に元の値へ戻し、もう一度 # ok set <名前> <元の値> <時刻 s> を送る
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Antmicro.Renode.Peripherals.VirtualBoard
{
    public class MotorConsole
    {
        public MotorConsole(Action<byte> send, Func<double> seconds)
        {
            this.send = send;
            this.seconds = seconds;
        }

        public void Add(string name, string unit, double min, double max, Func<double> get, Action<double> set)
        {
            items.Add(new Item { Name = name, Unit = unit, Min = min, Max = max, Get = get, Set = set });
        }

        // 故障を足す（0: 正常、1: 故障）
        public void AddFault(string name, Func<bool> get, Action<bool> set)
        {
            items.Add(new Item { Name = name, Unit = "-", Max = 1, IsFault = true,
                Get = () => get() ? 1 : 0, Set = v => set(v != 0) });
        }

        // 時間を決めた変更をやめる（値は、持ち主が元に戻す）
        public void Reset()
        {
            lock(sync)
            {
                items.ForEach(i => i.Remaining = 0);
                timed = false;
            }
        }

        // 時間を進め、決めた時間が過ぎた条件を元の値に戻す（モータの計算と同じスレッドで呼ぶ）
        public void Tick(double elapsed)
        {
            if(!timed)
            {
                return;
            }
            lock(sync)
            {
                foreach(var item in items)
                {
                    if(item.Remaining <= 0)
                    {
                        continue;
                    }
                    item.Remaining -= elapsed;
                    if(item.Remaining <= elapsed / 2) // 計算の刻みの半分までの誤差で合わせる
                    {
                        item.Remaining = 0;
                        item.Set(item.Original);
                        Accept(item);
                    }
                }
                timed = items.Exists(i => i.Remaining > 0);
            }
        }

        public void Receive(byte value)
        {
            lock(sync) // 窓口とモータの計算は、別のスレッドで動く
            {
                Add(value);
            }
        }

        private void Add(byte value)
        {
            if(value != (byte)'\n')
            {
                line.Add(value);
                if(line.Count > MaxLength)
                {
                    line.RemoveAt(0); // 長すぎる行は、ためずに捨てて断る
                    tooLong = true;
                }
                return;
            }
            var text = tooLong ? "" : Encoding.UTF8.GetString(line.ToArray()).Trim();
            var rejected = tooLong;
            line.Clear();
            tooLong = false;
            if(rejected)
            {
                Reply("# command error: 行が長すぎます");
            }
            else if(text.Length > 0)
            {
                Execute(text);
            }
        }

        private void Execute(string text)
        {
            var words = text.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
            if(words.Length == 1 && words[0] == "params")
            {
                foreach(var item in items)
                {
                    Reply($"# param {item.Name} {Text(item.Get())} {Text(item.Min)} {Text(item.Max)} {item.Unit} any");
                }
                Reply("# end params");
            }
            else if(words.Length == 3 && words[0] == "set")
            {
                Set(words[1], words[2], null);
            }
            else if(words.Length == 5 && words[0] == "set" && words[3] == "for")
            {
                Set(words[1], words[2], words[4]);
            }
            else
            {
                Reply($"# command error: 知らない指令です: {text}");
            }
        }

        private void Set(string name, string text, string time)
        {
            var item = items.Find(i => i.Name == name);
            if(item == null)
            {
                Reply($"# error set {name} その名前の条件はありません");
                return;
            }
            double value;
            if(!double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out value))
            {
                Reply($"# error set {name} 数ではありません: {text}");
                return;
            }
            if(!(value >= item.Min && value <= item.Max)) // NaN も断る
            {
                Reply($"# error set {name} 範囲は {Text(item.Min)}〜{Text(item.Max)} {item.Unit} です: {text}");
                return;
            }
            if(item.IsFault && value != 0 && value != 1)
            {
                Reply($"# error set {name} 0 か 1 にしてください: {text}");
                return;
            }
            double duration = 0;
            if(time != null && !(double.TryParse(time, NumberStyles.Float, CultureInfo.InvariantCulture, out duration)
                && duration >= MinDuration && duration <= MaxDuration))
            {
                Reply($"# error set {name} 時間は {Text(MinDuration)}〜{Text(MaxDuration)} s です: {time}");
                return;
            }
            if(item.Remaining <= 0)
            {
                item.Original = item.Get(); // 時間を決めた変更を重ねても、始めの値に戻す
            }
            item.Remaining = duration;
            item.Set(value);
            timed = items.Exists(i => i.Remaining > 0);
            Accept(item);
        }

        private void Accept(Item item)
        {
            Reply($"# ok set {item.Name} {Text(item.Get())} {seconds().ToString("F3", CultureInfo.InvariantCulture)}");
        }

        private void Reply(string text)
        {
            foreach(var b in Encoding.UTF8.GetBytes(text + "\n"))
            {
                send(b);
            }
        }

        private static string Text(double value)
        {
            return value.ToString("G6", CultureInfo.InvariantCulture);
        }

        private readonly Action<byte> send;
        private readonly Func<double> seconds;
        private readonly List<Item> items = new List<Item>();
        private readonly List<byte> line = new List<byte>();
        private readonly object sync = new object();
        private bool tooLong;
        private volatile bool timed; // 時間を決めた変更が残っているか

        private const double MinDuration = 0.001; // 時間を決めた変更の、最短と最長 [s]
        private const double MaxDuration = 60;
        private const int MaxLength = 64; // 1 行の長さの上限 [byte]

        private class Item
        {
            public string Name;
            public string Unit;
            public double Min;
            public double Max;
            public Func<double> Get;
            public Action<double> Set;
            public bool IsFault;     // 0 と 1 だけを受け付ける
            public double Original;  // 時間を決めた変更の前の値
            public double Remaining; // 元に戻すまでの時間 [s]（0: 戻さない）
        }
    }
}
