using System.Windows;
namespace Arcsec.Views;
public partial class PairWindow : Window
{
    public string Code => CodeBox.Text.Trim();
    public PairWindow(string fingerprint) { InitializeComponent(); FingerprintBox.Text=string.Join(" ",Enumerable.Range(0,fingerprint.Length/4).Select(i=>fingerprint.Substring(i*4,4))); }
    void Pair_Click(object sender,RoutedEventArgs e) { if(Code.Length==8 && Code.All(char.IsAsciiDigit))DialogResult=true; else CodeError.Visibility=Visibility.Visible; }
}
