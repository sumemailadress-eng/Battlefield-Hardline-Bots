using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;

namespace ThugbotLauncher
{
    public enum PadKey { None, Up, Down, Left, Right, Accept, Back, Extra, Shift, Save, Previous, Next }

    // A reconnect, focus change, or opening a modal requires neutral input first.
    // Only directions repeat. Holding A cannot execute two commands.
    public sealed class PadButtons
    {
        int previous = -1, direction;
        long repeatAt;
        public void Reset() { previous = -1; direction = 0; }
        public PadKey Update(int bits, long now)
        {
            if (bits < 0) { Reset(); return PadKey.None; }
            if (previous < 0) { if (bits == 0) previous = 0; return PadKey.None; }
            int pressed = bits & ~previous;
            previous = bits;
            if ((pressed & 8192) != 0) return PadKey.Back;
            if ((pressed & 4096) != 0) return PadKey.Accept;
            if ((pressed & 16384) != 0) return PadKey.Extra;
            if ((pressed & 32768) != 0) return PadKey.Shift;
            if ((pressed & 16) != 0) return PadKey.Save;
            if ((pressed & 256) != 0) return PadKey.Previous;
            if ((pressed & 512) != 0) return PadKey.Next;
            int d = bits & 15;
            if (d == 0) { direction = 0; return PadKey.None; }
            if (d == direction && now < repeatAt) return PadKey.None;
            repeatAt = now + (d == direction ? 150 : 400);
            direction = d;
            if ((d & 1) != 0) return PadKey.Up;
            if ((d & 2) != 0) return PadKey.Down;
            return (d & 4) != 0 ? PadKey.Left : PadKey.Right;
        }
    }

    sealed class PadListener : IDisposable
    {
        readonly Window window;
        readonly Action<PadKey> action;
        readonly DispatcherTimer timer = new DispatcherTimer();
        readonly Stopwatch clock = Stopwatch.StartNew();
        readonly PadButtons[] states = new PadButtons[4];
        readonly long[] probeAt = new long[4];
        int owner = -1;
        public PadListener(Window window, Action<PadKey> action)
        {
            this.window = window; this.action = action;
            for (int i = 0; i < 4; i++) states[i] = new PadButtons();
            timer.Interval = TimeSpan.FromMilliseconds(40);
            timer.Tick += Poll;
            window.Deactivated += Reset;
            window.Closed += Closed;
            timer.Start();
        }
        void Reset(object sender, EventArgs args)
        {
            owner = -1;
            foreach (PadButtons state in states) state.Reset();
        }
        void Poll(object sender, EventArgs args)
        {
            if (!window.IsActive || !window.IsEnabled) return;
            long now = clock.ElapsedMilliseconds;
            for (int i = 0; i < 4; i++)
            {
                if ((owner >= 0 && owner != i) || now < probeAt[i]) continue;
                int bits;
                try { bits = PadMenuInput.NavigationButtons(i); }
                catch (DllNotFoundException) { Dispose(); return; }
                if (bits < 0) { if (i == owner) owner = -1; probeAt[i] = now + 1000; }
                PadKey key = states[i].Update(bits, now);
                if (key == PadKey.None) continue;
                owner = i;
                action(key);
                return;
            }
        }
        void Closed(object sender, EventArgs args) { Dispose(); }
        public void Dispose()
        {
            timer.Stop(); timer.Tick -= Poll;
            window.Deactivated -= Reset; window.Closed -= Closed;
        }
    }

    sealed class PadOutline : Adorner
    {
        static readonly Pen Line = new Pen(Brushes.White, 3);
        static readonly Pen Edge = new Pen(Brushes.DodgerBlue, 6);
        public PadOutline(UIElement element) : base(element) { IsHitTestVisible = false; }
        protected override void OnRender(DrawingContext drawing)
        {
            Size s = AdornedElement.RenderSize;
            if (s.Width < 8 || s.Height < 8) return;
            Rect r = new Rect(3, 3, s.Width - 6, s.Height - 6);
            drawing.DrawRoundedRectangle(null, Edge, r, 3, 3);
            drawing.DrawRoundedRectangle(null, Line, r, 3, 3);
        }
    }

    public sealed class LauncherController
    {
        readonly Window window;
        readonly TextBlock hint;
        readonly string[][] servers = {
            new[]{"Play","BtnBackStart","Card1","Card2","Card3","Card4","BtnStart","BtnJoin"},
            new[]{"Server settings","BtnBotsDn","BtnBotsUp","BtnBotsOn","BtnTixDn","BtnTixUp","BtnVeh"},
            new[]{"Server actions","BtnNext","BtnRound","BtnRestart","BtnStop","BtnBackStop"},
            new[]{"Rotation","LstRot","BtnPlay","BtnUp","BtnDown","BtnRowMode","BtnRemove"},
            new[]{"Add maps","LstMaps","LstModes","BtnAdd","BtnAllMode","BtnFill"},
            new[]{"Profile","TxtProfUser","TxtProfPass","BtnProfSave"},
            new[]{"Tools","BtnLearned","Btn3D","BtnClassic"}
        };
        readonly string[][] maps = {
            new[]{"Map tools","BtnShow3D","LstReports","BtnMapReload","BtnMapBrowser"},
            new[]{"Backend","BtnBackStart","BtnBackStop"}
        };
        readonly PadListener listener;
        PadOutline outline;
        AdornerLayer layer;
        Control current;
        ListBox list;
        int cursor;
        int originalMode;
        bool activeAction;
        public bool Activating { get { return activeAction; } }

        public LauncherController(Window window)
        {
            this.window = window;
            hint = (TextBlock)window.FindName("PadHint");
            listener = new PadListener(window, Handle);
            window.PreviewMouseDown += delegate { Clear(); };
            window.PreviewKeyDown += delegate { Clear(); };
        }
        void Clear()
        {
            var modes = current as ComboBox;
            if (modes != null) modes.IsDropDownOpen = false;
            if (outline != null) layer.Remove(outline);
            outline = null; current = null; list = null;
            hint.Visibility = Visibility.Collapsed;
        }
        void Mark(FrameworkElement element)
        {
            if (outline != null) layer.Remove(outline);
            outline = null;
            element.BringIntoView();
            layer = AdornerLayer.GetAdornerLayer(element);
            if (layer != null) { outline = new PadOutline(element); layer.Add(outline); }
        }
        List<List<Control>> Groups(out List<string> labels)
        {
            var result = new List<List<Control>>();
            labels = new List<string>();
            bool onMaps = ((FrameworkElement)window.FindName("PageMaps")).IsVisible;
            foreach (string[] row in onMaps ? maps : servers)
            {
                var group = new List<Control>();
                for (int i = 1; i < row.Length; i++)
                {
                    Control control = window.FindName(row[i]) as Control;
                    if (control != null && control.IsEnabled && control.IsVisible) group.Add(control);
                }
                if (group.Count > 0) { result.Add(group); labels.Add(row[0]); }
            }
            return result;
        }
        static int Wrap(int value, int size) { return (value + size) % size; }
        void Select(Control control, string group)
        {
            current = control; list = null;
            control.Focus(); Mark(control);
            string label = control.Name;
            Button button = control as Button;
            if (button != null && button.Content is string) label = (string)button.Content;
            else if (label.StartsWith("Card")) label = "Server " + label.Substring(4);
            else if (label=="BtnJoin") label="Join server";
            else if (label=="LstRot") label="Map rotation";
            else if (label=="LstMaps") label="Available maps";
            else if (label=="LstModes") label="Game modes";
            else if (label=="LstReports") label="Learned maps";
            else if (label=="TxtProfUser") label="Username";
            else if (label=="TxtProfPass") label="Password";
            switch (control.Name)
            {
                case "BtnBotsDn": label="Fewer bots"; break;
                case "BtnBotsUp": label="More bots"; break;
                case "BtnTixDn": label="Fewer tickets"; break;
                case "BtnTixUp": label="More tickets"; break;
            }
            hint.Text = group + "  /  " + label + "     |     Up/down: control     Left/right: section     A: open     LB/RB: page";
            hint.Visibility = Visibility.Visible;
        }
        void MarkItem()
        {
            list.ScrollIntoView(list.Items[cursor]);
            list.UpdateLayout();
            var item = list.ItemContainerGenerator.ContainerFromIndex(cursor) as FrameworkElement;
            Mark(item ?? (FrameworkElement)list);
            hint.Text = (cursor+1) + " / " + list.Items.Count + "     |     Up/down: item     Left/right: jump     A: select     B: done"
                + (list.SelectionMode == SelectionMode.Extended ? "     X: toggle" : "");
        }
        public void Handle(PadKey key)
        {
            if (activeAction) return;
            activeAction = true;
            try { Navigate(key); }
            finally { activeAction = false; }
        }
        void Navigate(PadKey key)
        {
            if (key == PadKey.Previous || key == PadKey.Next)
            {
                string tab = key == PadKey.Next ? "TabMaps" : "TabServers";
                ((Button)window.FindName(tab)).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                current=null; list=null;
            }
            List<string> labels;
            var groups = Groups(out labels);
            if (groups.Count == 0) { Clear(); return; }
            int g = groups.FindIndex(group => group.Contains(current));
            if (g < 0)
            {
                var join = (Button)window.FindName("BtnJoin");
                if (current != null && current.Name == "BtnStart" && groups[0].Contains(join))
                    Select(join,labels[0]);
                else Select(groups[0][0], labels[0]);
                return;
            }
            var modes = current as ComboBox;
            if (modes != null && modes.IsDropDownOpen)
            {
                if (key == PadKey.Up || key == PadKey.Down)
                    modes.SelectedIndex = Wrap(modes.SelectedIndex + (key == PadKey.Up ? -1 : 1), modes.Items.Count);
                if (key == PadKey.Back) modes.SelectedIndex = originalMode;
                if (key == PadKey.Accept || key == PadKey.Back) modes.IsDropDownOpen = false;
                return;
            }
            int i = groups[g].IndexOf(current);
            if (list != null && list.Items.Count > 0)
            {
                cursor = Math.Min(cursor,list.Items.Count-1);
                if (key == PadKey.Back) { Select(current, labels[g]); return; }
                if (key == PadKey.Accept) {
                    list.SelectedIndex = cursor;
                    if (current.IsVisible) Select(current,labels[g]); else Clear();
                    return;
                }
                if (key == PadKey.Extra && list.SelectionMode == SelectionMode.Extended)
                {
                    object item = list.Items[cursor];
                    if (list.SelectedItems.Contains(item)) list.SelectedItems.Remove(item); else list.SelectedItems.Add(item);
                }
                if (key == PadKey.Up || key == PadKey.Down) cursor = Wrap(cursor+(key==PadKey.Up?-1:1),list.Items.Count);
                if (key == PadKey.Left || key == PadKey.Right) cursor = Math.Max(0,Math.Min(list.Items.Count-1,cursor+(key==PadKey.Left?-8:8)));
                MarkItem(); return;
            }
            list=null;
            if (key == PadKey.Back) { Select(groups[0][0],labels[0]); return; }
            if (key == PadKey.Left || key == PadKey.Right) { g=Wrap(g+(key==PadKey.Left?-1:1),groups.Count); i=0; }
            else if (key == PadKey.Up || key == PadKey.Down)
            {
                i += key==PadKey.Up?-1:1;
                if (i<0) { g=Wrap(g-1,groups.Count); i=groups[g].Count-1; }
                else if (i>=groups[g].Count) { g=Wrap(g+1,groups.Count); i=0; }
            }
            else if (key==PadKey.Accept)
            {
                var button=current as Button;
                var picker=current as ListBox;
                if (button!=null)
                {
                    button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                    var join=(Button)window.FindName("BtnJoin");
                    if (button.Name=="BtnStart" && !button.IsEnabled && join.IsEnabled && join.IsVisible)
                        Select(join,labels[g]);
                }
                else if (picker!=null && picker.Items.Count>0) { list=picker; cursor=Math.Max(0,picker.SelectedIndex); MarkItem(); }
                else if (modes != null && modes.Items.Count > 0)
                {
                    originalMode = modes.SelectedIndex;
                    modes.IsDropDownOpen = true;
                }
                else if (current is TextBox || current is PasswordBox) PadDialogs.Edit(window,current);
                return;
            }
            else return;
            Select(groups[g][i], labels[g]);
        }
    }
}
