using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;

namespace ThugbotLauncher
{
    public static class PadDialogs
    {
        static Window Dialog(Window owner, string title, int width)
        {
            return new Window { Owner=owner,Title=title,Width=Math.Min(width, SystemParameters.WorkArea.Width),
                SizeToContent=SizeToContent.Height,ResizeMode=ResizeMode.NoResize,ShowInTaskbar=false,
                WindowStartupLocation=WindowStartupLocation.CenterOwner,
                FontSize=18,Foreground=Brushes.White,Background=new SolidColorBrush(Color.FromRgb(12,24,40)) };
        }
        static Button Key(string label, Action action)
        {
            var button = new Button { Content=label,Margin=new Thickness(3),Padding=new Thickness(4,8,4,8),
                Foreground=Brushes.White,Background=Brushes.MidnightBlue,Focusable=false };
            button.Click += delegate { action(); };
            return button;
        }
        static void Highlight(Button[] keys,int index)
        {
            for (int k=0;k<keys.Length;k++) {
                keys[k].Background=k==index ? Brushes.White : Brushes.MidnightBlue;
                keys[k].Foreground=k==index ? Brushes.Black : Brushes.White;
            }
        }
        public static bool Confirm(Window owner,string message)
        {
            var dialog=Dialog(owner,"Thugbot",560);
            var panel=new StackPanel { Margin=new Thickness(20) };
            dialog.Content=panel;
            panel.Children.Add(new TextBlock { Text=message, TextWrapping=TextWrapping.Wrap, Margin=new Thickness(0,0,0,12) });
            var row=new UniformGrid { Rows=1 }; panel.Children.Add(row);
            Button[] buttons={Key("No",delegate {dialog.DialogResult=false;}),Key("Yes",delegate {dialog.DialogResult=true;})};
            foreach (var b in buttons) row.Children.Add(b);
            int index=0; Highlight(buttons,index);
            using (new PadListener(dialog,delegate(PadKey key) {
                if(key==PadKey.Left || key==PadKey.Right){index=1-index;Highlight(buttons,index);}
                if(key==PadKey.Accept)dialog.DialogResult=index==1;
                if(key==PadKey.Back)dialog.DialogResult=false;
            })) return dialog.ShowDialog()==true;
        }
        public static void Edit(Window owner,Control field)
        {
            var password=field as PasswordBox;
            var text=field as TextBox;
            var dialog=Dialog(owner,password!=null?"Enter password":"Enter username",710);
            var panel=new StackPanel { Margin=new Thickness(16) };dialog.Content=panel;
            var secret=new PasswordBox(); var plain=new TextBox();
            if(password!=null){secret.Password=password.Password;panel.Children.Add(secret);}
            else {plain.Text=text.Text;panel.Children.Add(plain);}
            var grid=new UniformGrid { Rows=4,Columns=10,Margin=new Thickness(0,12,0,5) }; panel.Children.Add(grid);
            string letters="1234567890qwertyuiopasdfghjkl@zxcvbnm._-";
            string symbols="!@#$%^&*()-_=+[]{};:'\",.<>/?\\|`~";
            bool upper=false, punctuation=false;
            int index=0;
            var keys=new Button[40];
            Action<string> append=delegate(string value) {
                if(password!=null)secret.Password+=value;else plain.AppendText(value);
            };
            Action erase=delegate {
                if(password!=null){if(secret.Password.Length>0)secret.Password=secret.Password.Substring(0,secret.Password.Length-1);}
                else if(plain.Text.Length>0)plain.Text=plain.Text.Substring(0,plain.Text.Length-1);
            };
            Action render=delegate {
                string chars=punctuation?symbols:(upper?letters.ToUpperInvariant():letters);
                index=Math.Min(index,chars.Length-1);
                for(int j=0;j<keys.Length;j++) {
                    keys[j].Content=j<chars.Length?chars[j].ToString():"";
                    keys[j].IsEnabled=j<chars.Length;
                }
                Highlight(keys,index);
            };
            for(int j=0;j<keys.Length;j++) {
                int at=j;keys[j]=Key("",delegate {index=at;append((string)keys[at].Content);render();});
                grid.Children.Add(keys[j]);
            }
            Action shift=delegate {upper=!upper;punctuation=false;render();};
            Action toggle=delegate {punctuation=!punctuation;render();};
            var row=new WrapPanel();panel.Children.Add(row);
            row.Children.Add(Key("X  Delete",erase));row.Children.Add(Key("Y  Shift",shift));
            row.Children.Add(Key("LB  Symbols",toggle));row.Children.Add(Key("RB  Space",delegate {append(" ");}));
            row.Children.Add(Key("Menu  Done",delegate {dialog.DialogResult=true;}));
            row.Children.Add(Key("B  Cancel",delegate {dialog.DialogResult=false;}));render();
            using (new PadListener(dialog,delegate(PadKey key){
                int n=punctuation?symbols.Length:letters.Length;
                switch(key){
                    case PadKey.Up:index=index<10?Math.Min(n-1,index+((n-1-index)/10)*10):index-10;break;
                    case PadKey.Down:index=index+10<n?index+10:index%10;break;
                    case PadKey.Left:index=(index+n-1)%n;break;
                    case PadKey.Right:index=(index+1)%n;break;
                    case PadKey.Extra:erase();return;
                    case PadKey.Shift:shift();return;
                    case PadKey.Previous:toggle();return;
                    case PadKey.Next:append(" ");return;
                    case PadKey.Back:dialog.DialogResult=false;return;
                    case PadKey.Save:dialog.DialogResult=true;return;
                    case PadKey.Accept:append((string)keys[index].Content);return;
                }
                render();
            })) {
                if(dialog.ShowDialog()==true) {if(password!=null)password.Password=secret.Password;else text.Text=plain.Text;}
            }
            secret.Clear();
        }
    }
}
