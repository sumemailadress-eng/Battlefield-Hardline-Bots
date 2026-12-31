param([switch]$Check)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName PresentationFramework
. "$PSScriptRoot\tools\HardlineMaps.ps1"
$base="$env:LOCALAPPDATA\ThugbotTraining"
[void][IO.Directory]::CreateDirectory($base)
[xml]$xml=@'
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" Title="ThugBot | Training Centre" Width="980" Height="735" MinWidth="790" MinHeight="595" Background="#101923" Foreground="#EBF3FB" FontFamily="Segoe UI" WindowStartupLocation="CenterScreen">
 <Window.Resources>
  <Style TargetType="Button"><Setter Property="Background" Value="#D4E4EC"/><Setter Property="Foreground" Value="#0B1823"/><Setter Property="BorderThickness" Value="0"/><Setter Property="Padding" Value="13,9"/><Setter Property="Margin" Value="0,4,8,4"/><Setter Property="FontWeight" Value="SemiBold"/></Style>
  <Style TargetType="TextBox"><Setter Property="Padding" Value="5"/><Setter Property="FontSize" Value="14"/><Setter Property="Margin" Value="0,4,10,8"/></Style>
  <Style TargetType="TextBlock"><Setter Property="Margin" Value="0,4,0,4"/></Style>
 </Window.Resources>
 <Grid Margin="22">
  <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
  <StackPanel>
   <TextBlock Text="TRAINING CENTRE" FontSize="25" FontWeight="Bold" Foreground="#FFAA50"/>
   <TextBlock Text="Hardline   /   Local dedicated servers   /   Baseline, training and validation" Foreground="#9AC6E3"/>
  </StackPanel>
  <Grid Grid.Row="1" Margin="0,12">
   <Grid.ColumnDefinitions><ColumnDefinition Width="255"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
   <DockPanel Margin="0,0,18,0">
    <ComboBox DockPanel.Dock="Top" x:Name="Mode" Padding="6" Margin="0,0,0,6"/>
    <StackPanel DockPanel.Dock="Top" Orientation="Horizontal"><Button x:Name="All" Content="Select all"/><Button x:Name="None" Content="Clear"/></StackPanel>
    <ListBox x:Name="Maps" SelectionMode="Multiple" Background="#172736" Foreground="White" BorderThickness="0" Padding="5" FontSize="14"/>
   </DockPanel>
   <DockPanel Grid.Column="1">
    <UniformGrid DockPanel.Dock="Top" Columns="4">
     <StackPanel><TextBlock Text="Parallel maps"/><TextBox x:Name="Parallel" Text="12"/></StackPanel>
     <StackPanel><TextBlock Text="Minutes per pass"/><TextBox x:Name="Minutes" Text="5"/></StackPanel>
     <StackPanel><TextBlock Text="Repeats per phase"/><TextBox x:Name="Reps" Text="2"/></StackPanel>
     <StackPanel><TextBlock Text="Bots (0 = auto)"/><TextBox x:Name="Bots" Text="0"/></StackPanel>
    </UniformGrid>
    <CheckBox DockPanel.Dock="Top" x:Name="Aim" Content="Enable aim learning in training copies" Foreground="#D4E4EC" Margin="0,4,0,4"/>
    <TextBlock DockPanel.Dock="Top" x:Name="Estimate" TextWrapping="Wrap" Foreground="#FFBC70"/>
    <TextBlock DockPanel.Dock="Top" x:Name="State" FontWeight="Bold" Text="Ready"/>
    <TextBlock DockPanel.Dock="Top" x:Name="Resources" Foreground="#8AD8C5"/>
    <TextBox x:Name="Feed" IsReadOnly="True" BorderThickness="0" FontFamily="Consolas" FontSize="13" Background="#07111B" Foreground="#DBEFFA" VerticalScrollBarVisibility="Auto" HorizontalScrollBarVisibility="Auto"/>
   </DockPanel>
  </Grid>
  <TextBlock Grid.Row="2" Text="Each map gets isolated files. Results stay local for review. Closing this panel leaves the session running." TextWrapping="Wrap"/>
  <WrapPanel Grid.Row="3"><Button x:Name="Go" Background="#FFAA50" Content="START TRAINING"/><Button x:Name="Stop" Content="Stop training"/><Button x:Name="Report" Content="Report"/><Button x:Name="Folder" Content="Session folder"/><Button x:Name="Help" Content="Guide"/></WrapPanel>
 </Grid>
</Window>
'@
$win=[Windows.Markup.XamlReader]::Load((New-Object Xml.XmlNodeReader $xml))
$u=@{}
foreach($id in 'Aim','Mode','Maps','All','None','Parallel','Minutes','Reps','Bots','Estimate','State','Resources','Feed','Go','Stop','Report','Folder','Help'){$u[$id]=$win.FindName($id)}
$aliases=@('*')+@($hardlineModes.Keys)
[void]$u.Mode.Items.Add('All supported modes')
foreach($key in $hardlineModes.Keys){[void]$u.Mode.Items.Add($hardlineModes[$key][1])}
function Show-Maps{
 $alias=$aliases[$u.Mode.SelectedIndex]
 $u.Maps.Items.Clear()
 foreach($m in $mapNames.Keys){
  if($alias -ne '*' -and $alias -notin $hardlineMapModes[$m].Split(' ')){continue}
  $row=New-Object Windows.Controls.ListBoxItem
  $row.Content=$mapNames[$m];$row.Tag=$m
  [void]$u.Maps.Items.Add($row)
 }
 $u.Maps.SelectAll()
}
function Estimate {
 $pairs=0
 foreach($item in $u.Maps.SelectedItems){
  if($u.Mode.SelectedIndex -eq 0){$pairs+=$hardlineMapModes[$item.Tag].Split(' ').Count}else{$pairs++}
 }
 $n=[math]::Max(1,[math]::Min([int]$u.Parallel.Text,$u.Maps.SelectedItems.Count))
 $minutes=[math]::Ceiling($pairs/$n)*3*[int]$u.Reps.Text*[double]$u.Minutes.Text
 $u.Estimate.Text="$pairs map/mode pairs. About $minutes minutes before loading and resource limits."
}
$u.Mode.Add_SelectionChanged({
 $u.Parallel.Text=if($aliases[$u.Mode.SelectedIndex] -in 'HIT0','HOS0','SQH0'){'27'}else{'12'}
 Show-Maps
})
$u.Mode.SelectedIndex=[Array]::IndexOf($aliases,'HOS0')
$u.All.Add_Click({$u.Maps.SelectAll()})
$u.None.Add_Click({$u.Maps.UnselectAll()})
$previous=Get-ChildItem $base -Directory -Filter 'Run-*'|Sort-Object CreationTime -Descending|Select-Object -First 1
$script:run=$previous.FullName
$u.Go.Add_Click({
 try{
  $maps=@($u.Maps.SelectedItems|ForEach-Object {$_.Tag}) -join ','
  $mode=if(!$u.Mode.SelectedIndex){'*'}else{$hardlineModes[$aliases[$u.Mode.SelectedIndex]][0]}
  $n=[int]$u.Parallel.Text;$seconds=[int]([double]$u.Minutes.Text*60);$reps=[int]$u.Reps.Text;$bots=[int]$u.Bots.Text
  if(!$maps -or $n -lt 1 -or $n -gt 27 -or $seconds -lt 15 -or $seconds -gt 14400 -or $reps -lt 1 -or $reps -gt 50 -or $bots -lt 0 -or $bots -gt 63){throw 'Select maps, 1-27 workers, 0.25-240 minutes, 1-50 repeats and 0-63 bots.'}
  $name='Run-'+(Get-Date -Format yyyyMMdd-HHmmss-fff)
  $script:run="$base\$name"
  [void][IO.Directory]::CreateDirectory($script:run)
  $shell=(Get-Process -Id $PID).Path
  $aimSwitch=if($u.Aim.IsChecked){'-AimLearning'}else{''}
  $process=Start-Process $shell -WindowStyle Hidden -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File ""$PSScriptRoot\Thugbot-Train.ps1"" -Modes $mode -Maps $maps -Parallel $n -Seconds $seconds -Repetitions $reps -Bots $bots -RunName $name $aimSwitch" -RedirectStandardError "$script:run\stderr.txt" -PassThru
  Set-Content "$script:run\controller.pid" $process.Id
  $u.Go.IsEnabled=$false;$u.State.Text='Starting workers...'
 }catch{[void][Windows.MessageBox]::Show($_.Exception.Message)}
})
$u.Stop.Add_Click({if($script:run){Set-Content "$script:run\STOP" 1;$u.State.Text='Stopping after the current sample...'}})
$u.Folder.Add_Click({Invoke-Item $(if($script:run){$script:run}else{$base})})
$u.Report.Add_Click({if(Test-Path "$script:run\report.html"){Invoke-Item "$script:run\report.html"}})
$u.Help.Add_Click({Invoke-Item "$PSScriptRoot\Training.txt"})
function Refresh-Training{
 try{Estimate}catch{$u.Estimate.Text='Check the training settings.'}
 if(!$script:run){$u.Stop.IsEnabled=$false;$u.Report.IsEnabled=$false;return}
 $dir=$script:run
 $open=!(Test-Path "$dir\finished.txt") -and (Test-Path "$dir\controller.pid") -and (Get-Process -Id ([int](Get-Content "$dir\controller.pid")) -ErrorAction SilentlyContinue)
 $u.Go.IsEnabled=!$open;$u.Stop.IsEnabled=[bool]$open;$u.Report.IsEnabled=Test-Path "$dir\report.html"
 $u.State.Text="$(if(!$open){'Ended   '})$(Get-Content "$dir\progress.txt" -ErrorAction SilentlyContinue)"
 $u.Resources.Text=Get-Content "$dir\resources.txt" -ErrorAction SilentlyContinue
 $lines=foreach($file in Get-ChildItem "$dir\Slot*.txt"|Sort-Object {[int]($_.BaseName.Substring(4))}){"$($file.BaseName)   $(Get-Content $file.FullName -ErrorAction SilentlyContinue)"}
 $u.Feed.Text=(@($lines)+@(Get-Content "$dir\errors.txt","$dir\stderr.txt" -Tail 5 -ErrorAction SilentlyContinue)) -join [Environment]::NewLine
}
Refresh-Training
if($Check){"Training UI loaded with $($u.Maps.Items.Count) maps. $($u.Estimate.Text)";return}
$timer=New-Object Windows.Threading.DispatcherTimer
$timer.Interval=[timespan]::FromSeconds(2)
$timer.Add_Tick({try{Refresh-Training}catch{$u.State.Text=$_.Exception.Message}})
$timer.Start()
[void]$win.ShowDialog()
$timer.Stop()
