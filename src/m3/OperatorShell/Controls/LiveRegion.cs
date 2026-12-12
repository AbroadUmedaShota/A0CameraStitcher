using System.Diagnostics;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Controls;
using System.Windows.Data;

namespace A0CameraStitcher.M3.OperatorShell.Controls;

/// <summary>
/// 文字の変化をスクリーンリーダーへ通知する添付プロパティ（Issue #238）。
/// <c>AutomationProperties.LiveSetting</c> は「この要素は通知領域である」という宣言にすぎず、
/// 文字が変わっても WPF は <see cref="AutomationEvents.LiveRegionChanged"/> を自動では発火しない。
/// ここでは TextBlock の Text を監視し、変化のたびにピアから同イベントを発火する。
/// <para>
/// 発火しない場合: ①空（空白のみを含む）への変化 ②LiveSetting が Off／未設定 ③要素の読み込み（Loaded）が済む前
/// （DataContext の初期反映で全領域が一斉に読み上げられるのを防ぐ）。
/// 非表示の間に変わった文字は、表示された時点で 1 回だけ通知する。
/// 同じ文字の再設定は WPF が変更通知を出さないため通知されない。同じ文言をもう一度読み上げたい場合は、
/// 空を挟んで再設定する（#228 の仕組みを維持する）。
/// 秒数のように文の一部だけが毎回変わる領域には <see cref="AnnounceKeyProperty"/> を付ける。付けた領域は、その値が変わった時だけ通知する。
/// </para>
/// </summary>
public static class LiveRegion
{
    public static readonly DependencyProperty AnnounceProperty = DependencyProperty.RegisterAttached(
        "Announce",
        typeof(bool),
        typeof(LiveRegion),
        new PropertyMetadata(false, OnAnnounceChanged));

    // TextBlock.Text を自分自身へ OneWay で束縛して変更を受け取る。DependencyPropertyDescriptor の
    // AddValueChanged と違い、静的な参照を作らないので要素が解放されなくなることがない。
    private static readonly DependencyProperty ObservedTextProperty = DependencyProperty.RegisterAttached(
        "ObservedText",
        typeof(string),
        typeof(LiveRegion),
        new PropertyMetadata(null, OnObservedTextChanged));

    /// <summary>
    /// 通知の単位を示す文字列（省略可）。付けた TextBlock は、文字が変わっても、この値が前回の通知から変わっていない間は通知しない。
    /// 文の一部（秒数など）だけが毎回変わる文を読み上げ直さないために使う。付けなければ、文字が変わるたびに通知する。
    /// </summary>
    public static readonly DependencyProperty AnnounceKeyProperty = DependencyProperty.RegisterAttached(
        "AnnounceKey",
        typeof(string),
        typeof(LiveRegion),
        new PropertyMetadata(null));

    // 最後に通知の判断をした時の AnnounceKey。
    private static readonly DependencyProperty LastKeyProperty = DependencyProperty.RegisterAttached(
        "LastKey",
        typeof(string),
        typeof(LiveRegion),
        new PropertyMetadata(null));

    // 非表示の間に文字が変わった（表示時に通知が必要）ことを覚える。
    private static readonly DependencyProperty PendingAnnouncementProperty = DependencyProperty.RegisterAttached(
        "PendingAnnouncement",
        typeof(bool),
        typeof(LiveRegion),
        new PropertyMetadata(false));

    /// <summary>
    /// 試験用の差し替え口。UI Automation のクライアント（ナレーター等）が居ない環境では
    /// <see cref="AutomationPeer.ListenerExists"/> が false になるため、発火の有無を観測できない。
    /// 既定は実際の購読者の有無を見る。
    /// </summary>
    internal static Func<bool> ListenerExists { get; set; } =
        static () => AutomationPeer.ListenerExists(AutomationEvents.LiveRegionChanged);

    /// <summary>試験用の差し替え口。既定はピアから LiveRegionChanged を発火する。</summary>
    internal static Action<AutomationPeer> RaiseLiveRegionChanged { get; set; } =
        static peer => peer.RaiseAutomationEvent(AutomationEvents.LiveRegionChanged);

    public static bool GetAnnounce(TextBlock element)
    {
        ArgumentNullException.ThrowIfNull(element);
        return (bool)element.GetValue(AnnounceProperty);
    }

    public static void SetAnnounce(TextBlock element, bool value)
    {
        ArgumentNullException.ThrowIfNull(element);
        element.SetValue(AnnounceProperty, value);
    }

    public static string? GetAnnounceKey(TextBlock element)
    {
        ArgumentNullException.ThrowIfNull(element);
        return (string?)element.GetValue(AnnounceKeyProperty);
    }

    public static void SetAnnounceKey(TextBlock element, string? value)
    {
        ArgumentNullException.ThrowIfNull(element);
        element.SetValue(AnnounceKeyProperty, value);
    }

    // AnnounceKey が付いていない（値が null の）要素は常に true。付いている要素は、前回の判断から値が変わった時だけ true。
    // 値は毎回この時点で束縛元から読み直す（Text の束縛が先に更新され、AnnounceKey の束縛がまだ古い値のことがあるため）。
    private static bool KeyChanged(TextBlock textBlock)
    {
        BindingOperations.GetBindingExpression(textBlock, AnnounceKeyProperty)?.UpdateTarget();
        if (textBlock.GetValue(AnnounceKeyProperty) is not string key)
        {
            return true;
        }

        var previous = textBlock.GetValue(LastKeyProperty) as string;
        textBlock.SetValue(LastKeyProperty, key);
        return !string.Equals(previous, key, StringComparison.Ordinal);
    }

    private static void OnAnnounceChanged(DependencyObject sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender is not TextBlock textBlock)
        {
            // TextBlock 以外の Text は監視できない。黙って無効にせず、設定ミスとして残す。
            if ((bool)e.NewValue)
            {
                Trace.TraceWarning(
                    $"LiveRegion.Announce is only supported on TextBlock; ignored on {sender.GetType().Name}.");
            }

            return;
        }

        if ((bool)e.NewValue)
        {
            textBlock.IsVisibleChanged += OnIsVisibleChanged;
            BindingOperations.SetBinding(
                textBlock,
                ObservedTextProperty,
                new Binding
                {
                    Source = textBlock,
                    Path = new PropertyPath(TextBlock.TextProperty),
                    Mode = BindingMode.OneWay,
                });
        }
        else
        {
            textBlock.IsVisibleChanged -= OnIsVisibleChanged;
            BindingOperations.ClearBinding(textBlock, ObservedTextProperty);
            textBlock.ClearValue(PendingAnnouncementProperty);
            textBlock.ClearValue(LastKeyProperty);
        }
    }

    private static void OnObservedTextChanged(DependencyObject sender, DependencyPropertyChangedEventArgs e)
    {
        // 束縛が最初に値を反映する時（旧値が null）は現在の表示を記録するだけで、変化ではない。
        // 前提: TextBlock.Text は null を保持せず空文字になるため、初回反映以外で旧値が null になることはない。
        if (sender is not TextBlock textBlock || e.OldValue is null)
        {
            return;
        }

        var keyChanged = KeyChanged(textBlock);
        if (string.IsNullOrWhiteSpace(e.NewValue as string))
        {
            // An empty text forgets the key that was last judged, so the next text is announced even when its key is the same as before
            // the empty text. The element keeps this promise by itself, whatever key the binding source gives while the text is empty.
            textBlock.ClearValue(PendingAnnouncementProperty);
            textBlock.ClearValue(LastKeyProperty);
            return;
        }

        if (!keyChanged)
        {
            return;
        }

        if (!textBlock.IsLoaded)
        {
            // 読み込み前。表示の準備中に束縛が最初の値を反映する分は通知せず、
            // 読み込みが済んだ後に変わった文字だけを通知する。
            return;
        }

        if (!textBlock.IsVisible)
        {
            textBlock.SetValue(PendingAnnouncementProperty, true);
            return;
        }

        Raise(textBlock);
    }

    private static void OnIsVisibleChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender is not TextBlock textBlock || !(bool)e.NewValue)
        {
            return;
        }

        if (!(bool)textBlock.GetValue(PendingAnnouncementProperty))
        {
            return;
        }

        textBlock.ClearValue(PendingAnnouncementProperty);
        if (!string.IsNullOrWhiteSpace(textBlock.Text))
        {
            Raise(textBlock);
        }
    }

    private static void Raise(TextBlock textBlock)
    {
        if (AutomationProperties.GetLiveSetting(textBlock) == AutomationLiveSetting.Off)
        {
            return;
        }

        if (!ListenerExists())
        {
            return;
        }

        var peer = UIElementAutomationPeer.FromElement(textBlock)
            ?? UIElementAutomationPeer.CreatePeerForElement(textBlock);
        if (peer is null)
        {
            return;
        }

        try
        {
            RaiseLiveRegionChanged(peer);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // 通知の失敗で状態遷移（Text を変えた側）を止めない。
            Trace.TraceWarning(
                $"LiveRegionChanged raise failed ({exception.GetType().Name}): {exception.Message}");
        }
    }
}
