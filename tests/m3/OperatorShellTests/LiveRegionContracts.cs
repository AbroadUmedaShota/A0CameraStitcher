using System.ComponentModel;
using System.Diagnostics;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Controls;
using A0CameraStitcher.M3.OperatorShell.Controls;

// Issue #238: LiveSetting を付けた TextBlock の文字が変わった時に LiveRegionChanged を発火する仕組みの試験。
// UI Automation のクライアントが居ない環境でも観測できるよう、LiveRegion の差し替え口で
// 「ピアへ LiveRegionChanged を発火する呼び出し」を記録し、回数と対象のピアで確かめる。
internal static class LiveRegionContracts
{
    internal static void Run()
    {
        var originalListenerExists = LiveRegion.ListenerExists;
        var originalRaise = LiveRegion.RaiseLiveRegionChanged;
        var raised = new List<AutomationPeer>();
        LiveRegion.ListenerExists = static () => true;
        LiveRegion.RaiseLiveRegionChanged = peer => raised.Add(peer);
        Window? window = null;
        try
        {
            var polite = new TextBlock { Text = "Ready" };
            AutomationProperties.SetLiveSetting(polite, AutomationLiveSetting.Polite);
            LiveRegion.SetAnnounce(polite, true);

            var assertive = new TextBlock();
            AutomationProperties.SetLiveSetting(assertive, AutomationLiveSetting.Assertive);
            LiveRegion.SetAnnounce(assertive, true);

            var off = new TextBlock { Text = "Off" };
            LiveRegion.SetAnnounce(off, true);

            var withoutAnnounce = new TextBlock { Text = "NoAnnounce" };
            AutomationProperties.SetLiveSetting(withoutAnnounce, AutomationLiveSetting.Polite);

            var bound = new TextBlock();
            AutomationProperties.SetLiveSetting(bound, AutomationLiveSetting.Polite);
            LiveRegion.SetAnnounce(bound, true);
            bound.SetBinding(TextBlock.TextProperty, new System.Windows.Data.Binding(nameof(TextSource.Message)));

            var hidden = new TextBlock { Visibility = Visibility.Collapsed };
            AutomationProperties.SetLiveSetting(hidden, AutomationLiveSetting.Polite);
            LiveRegion.SetAnnounce(hidden, true);

            // 親ごと折りたたまれる入れ子の TextBlock（表示へ戻した時に保留分が出るかを確かめる）。
            var nested = new TextBlock();
            AutomationProperties.SetLiveSetting(nested, AutomationLiveSetting.Polite);
            LiveRegion.SetAnnounce(nested, true);
            var nestedParent = new Border { Child = nested };

            // 保留中に Announce を外す／戻す試験用。
            var cancelled = new TextBlock { Visibility = Visibility.Collapsed };
            AutomationProperties.SetLiveSetting(cancelled, AutomationLiveSetting.Polite);
            LiveRegion.SetAnnounce(cancelled, true);

            var panel = new StackPanel();
            foreach (var element in new UIElement[] { polite, assertive, off, withoutAnnounce, bound, hidden, nestedParent, cancelled })
            {
                panel.Children.Add(element);
            }

            window = new Window
            {
                Content = panel,
                Width = 200,
                Height = 200,
                Left = -10000,
                Top = -10000,
                ShowActivated = false,
                ShowInTaskbar = false,
                WindowStyle = WindowStyle.None,
            };
            var source = new TextSource();
            window.DataContext = source;

            // 読み込み前の変化は通知しない（DataContext の初期反映で全領域が一斉に読み上げられるのを防ぐ）。
            polite.Text = "Before show";
            source.Message = "Bound before show";
            Check.Equal(0, raised.Count);

            window.Show();
            // 表示直後に束縛が最初の値を反映する分は通知しない。Loaded が済むまで待つ。
            window.Dispatcher.Invoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, static () => { });
            Check.True(window.IsLoaded, "The test window must be loaded before text changes are observed.");
            Check.True(hidden.IsLoaded, "A collapsed TextBlock must still be Loaded once its window is loaded; the pending-until-visible path relies on it.");
            Check.Equal(0, raised.Count);

            // 文字が変わると、そのテキストのピアから 1 回発火する。ピアは未作成でも作って使う。
            polite.Text = "Saved";
            Check.Equal(1, raised.Count);
            Check.True(
                raised[0] is UIElementAutomationPeer { Owner: var owner } && ReferenceEquals(owner, polite),
                "The peer raised for a changed TextBlock must be that TextBlock's own peer.");
            Check.True(
                raised[0].GetLiveSetting() == AutomationLiveSetting.Polite,
                "The peer must report the LiveSetting declared in markup.");

            // 同じ文字の再設定は WPF が変更通知を出さないので発火しない。
            polite.Text = "Saved";
            Check.Equal(1, raised.Count);

            // 空・空白への変化では発火しない。空を挟めば、同じ文言でもう一度発火する（#228 の仕組み）。
            polite.Text = string.Empty;
            Check.Equal(1, raised.Count);
            polite.Text = "   ";
            Check.Equal(1, raised.Count);
            polite.Text = "Saved";
            Check.Equal(2, raised.Count);

            // 別の文字への変化は毎回発火する。
            polite.Text = "Saved again";
            Check.Equal(3, raised.Count);

            // 初期値が空の領域も、後から文字が入れば発火し、対象は自分のピア。
            assertive.Text = "Blocked";
            Check.Equal(4, raised.Count);
            Check.True(
                raised[3] is UIElementAutomationPeer { Owner: var assertiveOwner } && ReferenceEquals(assertiveOwner, assertive)
                && raised[3].GetLiveSetting() == AutomationLiveSetting.Assertive,
                "An assertive region must raise from its own peer and keep its Assertive setting.");

            // LiveSetting が Off／Announce 無しは発火しない。
            off.Text = "Off changed";
            withoutAnnounce.Text = "NoAnnounce changed";
            Check.Equal(4, raised.Count);

            // 束縛した Text の変化でも発火する。
            source.Message = "Bound changed";
            Check.Equal(5, raised.Count);
            Check.True(
                raised[4] is UIElementAutomationPeer { Owner: var boundOwner } && ReferenceEquals(boundOwner, bound),
                "A bound Text change must raise from the bound TextBlock's peer.");
            source.Message = string.Empty;
            Check.Equal(5, raised.Count);

            // 非表示の間に変わった文字は、表示された時に 1 回だけ発火する。非表示の間は発火しない。
            hidden.Text = "Notice";
            Check.Equal(5, raised.Count);
            hidden.Visibility = Visibility.Visible;
            Check.Equal(6, raised.Count);
            hidden.Visibility = Visibility.Collapsed;
            hidden.Visibility = Visibility.Visible;
            Check.Equal(6, raised.Count);

            // 非表示の間に空へ戻ったら、表示しても発火しない。
            hidden.Visibility = Visibility.Collapsed;
            hidden.Text = "Transient";
            hidden.Text = string.Empty;
            hidden.Visibility = Visibility.Visible;
            Check.Equal(6, raised.Count);

            // 親の Border を折りたたんでいる間に変わった文字は、親を表示へ戻した時に 1 回だけ発火する。
            nestedParent.Visibility = Visibility.Collapsed;
            nested.Text = "Nested notice";
            Check.Equal(6, raised.Count);
            nestedParent.Visibility = Visibility.Visible;
            Check.Equal(7, raised.Count);
            Check.True(
                raised[6] is UIElementAutomationPeer { Owner: var nestedOwner } && ReferenceEquals(nestedOwner, nested),
                "The pending notice must be raised from the nested TextBlock's own peer.");
            nestedParent.Visibility = Visibility.Collapsed;
            nestedParent.Visibility = Visibility.Visible;
            Check.Equal(7, raised.Count);

            // 保留中に Announce を外したら、表示しても発火しない。付け直しても取り消した保留は復活しない。
            cancelled.Text = "Cancelled notice";
            Check.Equal(7, raised.Count);
            LiveRegion.SetAnnounce(cancelled, false);
            cancelled.Visibility = Visibility.Visible;
            Check.Equal(7, raised.Count);
            LiveRegion.SetAnnounce(cancelled, true);
            cancelled.Visibility = Visibility.Collapsed;
            cancelled.Visibility = Visibility.Visible;
            Check.Equal(7, raised.Count);

            // 購読者（UI Automation のクライアント）が居なければ発火しない。
            LiveRegion.ListenerExists = static () => false;
            polite.Text = "No listener";
            Check.Equal(7, raised.Count);
            LiveRegion.ListenerExists = static () => true;

            // Announce を外せば監視を止める。
            LiveRegion.SetAnnounce(polite, false);
            polite.Text = "Detached";
            Check.Equal(7, raised.Count);

            // 発火が例外で失敗しても、Text を変えた側へは伝えず Trace に残す。次の変化は通常どおり発火する。
            using (var traceCapture = new TraceCapture())
            {
                LiveRegion.RaiseLiveRegionChanged = static _ => throw new InvalidOperationException("raise failure");
                assertive.Text = "Raise fails";
                Check.True(
                    traceCapture.Messages.Exists(static message => message.Contains("raise failed", StringComparison.Ordinal)),
                    "A failed LiveRegionChanged raise must be recorded in Trace, not thrown to the caller that changed the text.");
                Check.Equal("Raise fails", assertive.Text);
                LiveRegion.RaiseLiveRegionChanged = peer => raised.Add(peer);
                assertive.Text = "Raise recovers";
                Check.Equal(8, raised.Count);

                // TextBlock 以外に付けた Announce は監視できないので、黙って無効にせず Trace に残す。
                var border = new Border();
                border.SetValue(LiveRegion.AnnounceProperty, true);
                Check.True(
                    traceCapture.Messages.Exists(static message => message.Contains("only supported on TextBlock", StringComparison.Ordinal)),
                    "Announce on a non-TextBlock element must be recorded in Trace.");
            }

            // OnObservedTextChanged の前提: TextBlock.Text は null を保持せず空文字になる。
            Check.True(new TextBlock { Text = null }.Text == string.Empty, "TextBlock.Text must coerce null to an empty string; LiveRegion relies on it to tell the first binding pass from a change.");

            // 実際の差し替え口（既定）に戻しても例外なく動く。既定の発火は raised に記録されないため、
            // ここで確かめるのは例外が出ないことだけで、実クライアント（ナレーター等）での発火は試験の範囲外。
            LiveRegion.ListenerExists = originalListenerExists;
            LiveRegion.RaiseLiveRegionChanged = originalRaise;
            assertive.Text = "Default path";
            Check.Equal(8, raised.Count);

            // ウィンドウを閉じた後は、文字を変えても発火しない。Close 直後は Loaded がまだ外れていない
            // （Unloaded は遅れて届く）ので、非表示扱いで保留に回ることで止まる。Unloaded が届いた後は IsLoaded で止まる。
            LiveRegion.ListenerExists = static () => true;
            LiveRegion.RaiseLiveRegionChanged = peer => raised.Add(peer);
            var closedWindow = window;
            window = null; // finally での二重 Close を避ける。
            closedWindow.Close();
            assertive.Text = "After close";
            source.Message = "Bound after close";
            nested.Text = "Nested after close";
            hidden.Text = "Hidden after close";
            Check.Equal(8, raised.Count);
            closedWindow.Dispatcher.Invoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, static () => { });
            Check.False(closedWindow.IsLoaded, "The window must be unloaded once the dispatcher has drained after Close.");
            assertive.Text = "After unload";
            source.Message = "Bound after unload";
            nested.Text = "Nested after unload";
            hidden.Visibility = Visibility.Visible;
            hidden.Text = "Hidden after unload";
            Check.Equal(8, raised.Count);
        }
        finally
        {
            LiveRegion.ListenerExists = originalListenerExists;
            LiveRegion.RaiseLiveRegionChanged = originalRaise;
            window?.Close();
        }

        RunAnnounceKey();
    }

    // A region with an AnnounceKey is announced when the key changes, not when only its text does (a sentence whose seconds count down).
    // An empty text forgets the key, whatever key the source gives with it, so the same key after an empty text is announced again. The
    // source below tells the text before the key, as a view model that tells all of its properties in turn does. A region without a key is
    // announced at every change of its text, as before.
    private static void RunAnnounceKey()
    {
        var originalListenerExists = LiveRegion.ListenerExists;
        var originalRaise = LiveRegion.RaiseLiveRegionChanged;
        var raised = new List<AutomationPeer>();
        LiveRegion.ListenerExists = static () => true;
        LiveRegion.RaiseLiveRegionChanged = peer => raised.Add(peer);
        Window? window = null;
        try
        {
            var keyed = new TextBlock();
            AutomationProperties.SetLiveSetting(keyed, AutomationLiveSetting.Polite);
            LiveRegion.SetAnnounce(keyed, true);
            keyed.SetBinding(TextBlock.TextProperty, new System.Windows.Data.Binding(nameof(KeyedSource.Message)));
            keyed.SetBinding(LiveRegion.AnnounceKeyProperty, new System.Windows.Data.Binding(nameof(KeyedSource.Key)));

            var unkeyed = new TextBlock();
            AutomationProperties.SetLiveSetting(unkeyed, AutomationLiveSetting.Polite);
            LiveRegion.SetAnnounce(unkeyed, true);
            unkeyed.SetBinding(TextBlock.TextProperty, new System.Windows.Data.Binding(nameof(KeyedSource.Message)));

            var panel = new StackPanel();
            panel.Children.Add(keyed);
            panel.Children.Add(unkeyed);
            var source = new KeyedSource();
            window = new Window
            {
                Content = panel,
                DataContext = source,
                Width = 200,
                Height = 200,
                Left = -10000,
                Top = -10000,
                ShowActivated = false,
                ShowInTaskbar = false,
                WindowStyle = WindowStyle.None,
            };
            window.Show();
            window.Dispatcher.Invoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, static () => { });
            Check.True(window.IsLoaded && keyed.IsLoaded, "The test window must be loaded before text changes are observed.");
            Check.Equal(0, raised.Count);

            int RaisedFor(TextBlock element) =>
                raised.Count(peer => peer is UIElementAutomationPeer { Owner: var owner } && ReferenceEquals(owner, element));

            // The first text with its key: announced, from the region's own peer.
            source.Set("starting, 3 seconds", "starting");
            Check.Equal("starting, 3 seconds", keyed.Text);
            Check.Equal(1, RaisedFor(keyed));
            Check.Equal(1, RaisedFor(unkeyed));

            // The text changes and the key does not: nothing is announced for the keyed region. The region without a key is announced.
            source.Set("starting, 2 seconds", "starting");
            Check.Equal(1, RaisedFor(keyed));
            Check.Equal(2, RaisedFor(unkeyed));
            source.Set("starting, 1 second", "starting");
            Check.Equal(1, RaisedFor(keyed));

            // The key changes: announced once, and not again while only the text changes.
            source.Set("stopped, 9 seconds", "stopped");
            Check.Equal(2, RaisedFor(keyed));
            source.Set("stopped, 8 seconds", "stopped");
            Check.Equal(2, RaisedFor(keyed));

            // An empty text with an empty key, then the same key as before it: announced again.
            source.Set(string.Empty, string.Empty);
            Check.Equal(2, RaisedFor(keyed));
            source.Set("stopped, 7 seconds", "stopped");
            Check.Equal(3, RaisedFor(keyed));

            // An empty text while the source keeps the key, then the same key: announced again. The region forgets the key by itself.
            source.Set(string.Empty, "stopped");
            Check.Equal(3, RaisedFor(keyed));
            source.Set("stopped, 6 seconds", "stopped");
            Check.Equal(4, RaisedFor(keyed));

            // The key changes while the region is not shown: announced once when it is shown, however often the text changed meanwhile.
            keyed.Visibility = Visibility.Collapsed;
            source.Set("starting, 5 seconds", "starting");
            source.Set("starting, 4 seconds", "starting");
            Check.Equal(4, RaisedFor(keyed));
            keyed.Visibility = Visibility.Visible;
            Check.Equal(5, RaisedFor(keyed));
            keyed.Visibility = Visibility.Collapsed;
            keyed.Visibility = Visibility.Visible;
            Check.Equal(5, RaisedFor(keyed));

            // Only the text changes while the region is not shown: nothing waits for it to be shown.
            keyed.Visibility = Visibility.Collapsed;
            source.Set("starting, 3 seconds", "starting");
            keyed.Visibility = Visibility.Visible;
            Check.Equal(5, RaisedFor(keyed));

            // The region without a key was announced at every change to a text that is not empty: ten in all.
            Check.Equal(10, RaisedFor(unkeyed));
        }
        finally
        {
            LiveRegion.ListenerExists = originalListenerExists;
            LiveRegion.RaiseLiveRegionChanged = originalRaise;
            window?.Close();
        }
    }

    // A source that tells its text before its key when both change together.
    private sealed class KeyedSource : INotifyPropertyChanged
    {
        public event PropertyChangedEventHandler? PropertyChanged;

        public string Message { get; private set; } = string.Empty;

        public string Key { get; private set; } = string.Empty;

        public void Set(string message, string key)
        {
            Message = message;
            Key = key;
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Message)));
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Key)));
        }
    }

    private sealed class TraceCapture : TraceListener
    {
        public TraceCapture() => Trace.Listeners.Add(this);

        public List<string> Messages { get; } = new();

        public override void Write(string? message) => Messages.Add(message ?? string.Empty);

        public override void WriteLine(string? message) => Messages.Add(message ?? string.Empty);

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                Trace.Listeners.Remove(this);
            }

            base.Dispose(disposing);
        }
    }

    private sealed class TextSource : INotifyPropertyChanged
    {
        private string _message = string.Empty;

        public event PropertyChangedEventHandler? PropertyChanged;

        public string Message
        {
            get => _message;
            set
            {
                if (_message == value)
                {
                    return;
                }

                _message = value;
                PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Message)));
            }
        }
    }
}
