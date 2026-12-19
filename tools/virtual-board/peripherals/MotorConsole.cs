// 仮想モータの条件を、動かしながら外から変えるための窓口（1 行 1 指令の文字の通信）
//
// 受け付けるのは、ここに登録した条件の読み出しと変更だけ。Renode のモニタと違い、ほかの操作はできない。
// 返事は、調整用のファームウェアの設定値（SPEC-PARAM-001）と同じ形なので、波形表示ツールは同じ読み方ができる。
//   params             → # param <名前> <今の値> <最小> <最大> <単位> any、# end params
//   set <名前> <値>    → # ok set <名前> <値> <リセットからの時刻 s>、または # error set <名前> <理由>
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

        public void Receive(byte value)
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
                Set(words[1], words[2]);
            }
            else
            {
                Reply($"# command error: 知らない指令です: {text}");
            }
        }

        private void Set(string name, string text)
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
            item.Set(value);
            Reply($"# ok set {name} {Text(value)} {seconds().ToString("F3", CultureInfo.InvariantCulture)}");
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
        private bool tooLong;

        private const int MaxLength = 64; // 1 行の長さの上限 [byte]

        private class Item
        {
            public string Name;
            public string Unit;
            public double Min;
            public double Max;
            public Func<double> Get;
            public Action<double> Set;
        }
    }
}
