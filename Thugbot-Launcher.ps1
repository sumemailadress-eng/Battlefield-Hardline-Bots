# Thugbot Launcher: one window for the Hardline backend, servers, bots and map tools.
#   - starts the backend: MySQL, the web server (Apache), the redirector and the Hardline emulator (BlazeServerH)
#   - Servers 1 - 4 (BF-Portable's !StartServer.bat ... !StartServer4.bat): start / stop each, bots per server,
#     and each server's own map list (Instance*\Admin\MapList.txt) with the mode per map
#   - JOIN: starts the game straight into the selected server (the same bfhlan:// link the web server browser uses)
# Thugbot-UseOut.txt next to this file (optional): while it exists, out\ThugbotCore.dll is installed as it is, no rebuild.
# Run Thugbot-Launcher.bat. THUGBOT_LAUNCHER_TEST=1: reads everything and prints what it found, starts nothing.
param([string]$Portable = '')
$ErrorActionPreference = 'Continue'
. (Join-Path $PSScriptRoot 'Thugbot-Paths.ps1')
. (Join-Path $PSScriptRoot 'tools\HardlineMaps.ps1')
$cfg = Get-ThugbotConfig -Quiet
if (-not $Portable) { $Portable = $cfg.Portable }
$server = if ($cfg.Server) { $cfg.Server } else { Join-Path $Portable 'Battlefield_BFH_Server' }
$emuDir = if ($cfg.Emulator) { $cfg.Emulator } else { Join-Path $Portable 'BFH-EMU' }
$xampp = Join-Path $Portable 'xampp'
$redirDir = Join-Path $Portable 'Redirector'
$clientDir = $cfg.Client
$reportDir = Join-Path $server 'Thugbot_report'
$map3dDir = Join-Path $PSScriptRoot 'tools\Map3D'; $map3dPort = 8643
$libDir = Join-Path $PSScriptRoot 'lib\WebView2'
$webData = Join-Path $env:LOCALAPPDATA 'Thugbot\WebView2'
$launcherDir = if ($cfg.Launcher) { Split-Path $cfg.Launcher } else { Join-Path $Portable 'Client-Files\BF-Launcher' }

# ---------------------------------------------------------------- launcher settings (bots per server etc.)
$setPath = Join-Path $PSScriptRoot 'Thugbot-Launcher.ini'
$set = @{ Selected = '1'; Persona = ''; ProfileUser = ''; ProfilePass = ''; Bots1 = '63'; Bots2 = '63'; Bots3 = '63'; Bots4 = '63'; BotsOn1 = '1'; BotsOn2 = '1'; BotsOn3 = '1'; BotsOn4 = '1' }
if (Test-Path $setPath) { foreach ($l in Get-Content $setPath) { if ($l -match '^\s*([A-Za-z0-9]+)\s*=\s*(.*?)\s*$') { $set[$Matches[1]] = $Matches[2] } } }
function Save-Settings {
    $lines = @('; Thugbot Launcher settings (the launcher writes this)')
    foreach ($k in ($set.Keys | Sort-Object)) { $lines += "$k=$($set[$k])" }
    try { Set-Content $setPath $lines -Encoding ascii } catch {}
}

# ---------------------------------------------------------------- maps and modes
$installedMaps = Get-HardlineMaps $server
$mapCodes = @($installedMaps.Keys)
$botModes = @('TurfWarLarge0', 'TurfWarSmall0', 'TeamDeathMatch0')
$modes = @(foreach ($mode in $hardlineModes.Values) { , @($mode[0], $mode[1], ($botModes -contains $mode[0])) })
# Hardline map pictures (see Get-Thumb below)
$thumbFiles = @{}
foreach ($dir in @((Join-Path $xampp 'htdocs\bfh\img\maps'))) {
    if (-not (Test-Path $dir)) { continue }
    foreach ($f in Get-ChildItem $dir -File -ErrorAction SilentlyContinue) {
        $k = $f.BaseName.ToLower(); if ($f.Extension -match '^\.(jpg|jpeg|png)$' -and -not $thumbFiles.ContainsKey($k)) { $thumbFiles[$k] = $f.FullName }
    }
}
function Map-Name($code) { $n = $mapNames[([string]$code).ToLower()]; if ($n) { $n } else { $code } }
function Mode-Name($code) { foreach ($m in $modes) { if ($m[0] -ieq $code) { return $m[1] } }; $code }

# ---------------------------------------------------------------- servers 1 - 4 (read from BF-Portable's own start files)
function Read-Bat($path) {
    $h = @{}
    if (-not (Test-Path $path)) { return $h }
    $t = Get-Content $path -Raw
    foreach ($k in 'INSTANCEDIRECTORY', 'SERVERNAME', 'GAMEPORT', 'REMOTEADMINPORT', 'ADMINPASSWORD') { if ($t -match "(?m)^set $k=(.*?)\s*$") { $h[$k] = $Matches[1] } }
    if ($t -match '-Login\s+(\S+)') { $h['LOGIN'] = $Matches[1] }
    return $h
}
$srv = @{}
foreach ($n in 1..4) {
    $stock = Join-Path $server $(if ($n -eq 1) { '!StartServer.bat' } else { "!StartServer$n.bat" })
    $b = Read-Bat $stock
    $inst = if ($b.INSTANCEDIRECTORY) { $b.INSTANCEDIRECTORY -replace '%~dp0', ($server.TrimEnd('\') + '\') } else { Join-Path $server $(if ($n -eq 1) { 'Instance' } else { "Instance$n" }) }
    $srv[$n] = @{
        N = $n; Stock = $stock; BotBat = Join-Path $server $(if ($n -eq 1) { '!StartServer-Bots.bat' } else { "!StartServer-Bots$n.bat" })
        Name = $(if ($b.SERVERNAME) { $b.SERVERNAME } else { "BF Hardline Server $n" })
        GamePort = $(if ($b.GAMEPORT) { [int]$b.GAMEPORT } else { 25199 + $n })
        RconPort = $(if ($b.REMOTEADMINPORT) { [int]$b.REMOTEADMINPORT } else { 47599 + $n })
        Pass = $b.ADMINPASSWORD; Login = $(if ($b.LOGIN) { $b.LOGIN } else { "bfh_$n" })
        MapList = Join-Path $inst 'Admin\MapList.txt'
        StartupMapList = Join-Path $inst 'Admin\MapList.txt'
        StartupRcon = $(if ($b.REMOTEADMINPORT) { [int]$b.REMOTEADMINPORT } else { 47599 + $n })
        StartupPass = $b.ADMINPASSWORD
        State = 'off'; Info = $null; Pid = 0; PicMap = ''; SpawnBots = 0
    }
}

# ---------------------------------------------------------------- RCON
function Send-Packet($stream, [int]$seq, [string[]]$words) {
    $body = New-Object IO.MemoryStream
    foreach ($w in $words) {
        $b = [Text.Encoding]::ASCII.GetBytes($w)
        $body.Write([BitConverter]::GetBytes([int]$b.Length), 0, 4); $body.Write($b, 0, $b.Length); $body.WriteByte(0)
    }
    $wb = $body.ToArray()
    $hdr = [BitConverter]::GetBytes([int]($seq -band 0x3fffffff)) + [BitConverter]::GetBytes([int](12 + $wb.Length)) + [BitConverter]::GetBytes([int]$words.Count)
    $stream.Write($hdr + $wb, 0, 12 + $wb.Length)
}
function Read-Exact($stream, [int]$n) {
    $buf = New-Object byte[] $n; $got = 0
    while ($got -lt $n) { $r = $stream.Read($buf, $got, $n - $got); if ($r -le 0) { throw 'connection closed' }; $got += $r }
    return $buf
}
function Read-Packet($stream) {
    $h = Read-Exact $stream 12
    $size = [BitConverter]::ToInt32($h, 4); $count = [BitConverter]::ToInt32($h, 8)
    $b = Read-Exact $stream ($size - 12); $o = 0; $words = @()
    for ($i = 0; $i -lt $count; $i++) { $len = [BitConverter]::ToInt32($b, $o); $words += [Text.Encoding]::ASCII.GetString($b, $o + 4, $len); $o += 5 + $len }
    return , $words
}
# one word array per command, or $null when that server doesn't answer
function Invoke-Rcon($s, [object[]]$commands) {
    $c = New-Object Net.Sockets.TcpClient
    try {
        $iar = $c.BeginConnect('127.0.0.1', $s.RconPort, $null, $null)
        if (-not $iar.AsyncWaitHandle.WaitOne(600)) { return $null }
        $c.EndConnect($iar); $st = $c.GetStream(); $st.ReadTimeout = 4000; $seq = 1
        if ($s.Pass) {
            Send-Packet $st $seq @('login.plainText', $s.Pass); $seq++
            $login = Read-Packet $st
            if ($login[0] -ne 'OK') { return , @(, $login) }
        }
        $out = @()
        foreach ($cmd in $commands) { Send-Packet $st $seq ([string[]]$cmd); $seq++; $out += , (Read-Packet $st) }
        return , $out
    } catch { return $null } finally { $c.Dispose() }
}

# ---------------------------------------------------------------- processes
function Get-ServerProcs {
    if (-not (Get-Process bfh_server_Final -ErrorAction SilentlyContinue)) { return @() }
    return @(Get-CimInstance Win32_Process -Filter "Name='bfh_server_Final.exe'" -ErrorAction SilentlyContinue)
}
function Find-ServerPid($s, $procs) {
    foreach ($p in $procs) { if ($p.CommandLine -and $p.CommandLine -match "-GamePort\s+$($s.GamePort)(\D|$)") { return [int]$p.ProcessId } }
    return 0
}
function Port-Open([int]$port) {
    try { $c = New-Object Net.Sockets.TcpClient; $iar = $c.BeginConnect('127.0.0.1', $port, $null, $null); $ok = $iar.AsyncWaitHandle.WaitOne(300) -and $c.Connected; $c.Close(); return $ok } catch { return $false }
}
$services = [ordered]@{
    mysql = @{ Name = 'MYSQL'; Proc = 'mysqld' }
    web   = @{ Name = 'WEB SERVER'; Proc = 'httpd' }
    redir = @{ Name = 'REDIRECTOR'; Proc = 'gosredirector.ea.com' }
    emu   = @{ Name = 'HARDLINE EMU'; Proc = 'BlazeServerH' }
}
function Svc-Running($key) { [bool](Get-Process $services[$key].Proc -ErrorAction SilentlyContinue) }

# ================================================================ window
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase

$cardXaml = ''
foreach ($n in 1..4) {
    $cardXaml += @"
<Button x:Name="Card$n" Grid.Column="$($n - 1)" Style="{StaticResource Card}" Tag="$n" Margin="0,0,$(if ($n -lt 4) { '10' } else { '0' }),0">
  <Grid>
  <Image x:Name="CardImg$n" ClipToBounds="True" Stretch="UniformToFill" Opacity="0.55" Margin="-14,-10,-14,-10"/>
  <Rectangle Margin="-14,-10,-14,-10">
    <Rectangle.Fill>
      <LinearGradientBrush StartPoint="0,0" EndPoint="1,0">
        <GradientStop Color="#F2141416" Offset="0"/><GradientStop Color="#B0141416" Offset="0.55"/><GradientStop Color="#30141416" Offset="1"/>
      </LinearGradientBrush>
    </Rectangle.Fill>
  </Rectangle>
  <Grid>
    <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
    <DockPanel>
      <TextBlock DockPanel.Dock="Right" x:Name="CardState$n" Text="OFFLINE" FontFamily="Consolas" FontSize="12" Foreground="{StaticResource Dim}" VerticalAlignment="Center"/>
      <TextBlock Text="SERVER $n" FontFamily="{StaticResource Head}" FontSize="22" Foreground="{StaticResource Txt}"/>
    </DockPanel>
    <TextBlock Grid.Row="1" x:Name="CardName$n" Text="" FontSize="11" Foreground="{StaticResource Dim}" TextTrimming="CharacterEllipsis"/>
    <TextBlock Grid.Row="2" x:Name="CardMap$n" Text="-" Margin="0,6,0,0" FontSize="13" Foreground="{StaticResource Txt}" TextTrimming="CharacterEllipsis"/>
    <TextBlock Grid.Row="3" x:Name="CardPlayers$n" Text="" FontFamily="Consolas" FontSize="12" Foreground="{StaticResource Blue}"/>
    <Button Grid.Row="4" x:Name="CardJoin$n" Style="{StaticResource OBtn}" Tag="$n" Content="&#9654; JOIN" Margin="0,8,0,0" Padding="0,4" FontSize="15" Visibility="Collapsed" ToolTip="Join server $n with the game"/>
  </Grid>
  </Grid>
</Button>
"@
}

$xamlText = @'
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        Title="Thugbot Launcher" Width="1220" Height="900" MinWidth="1060" MinHeight="760"
        WindowStartupLocation="CenterScreen" Background="#08080A" FontFamily="Bahnschrift, Segoe UI" Foreground="#EEE7DF">
  <Window.Resources>
    <SolidColorBrush x:Key="Blue" Color="#FFFFFF"/>
    <SolidColorBrush x:Key="Orange" Color="#FF6A00"/>
    <SolidColorBrush x:Key="Txt" Color="#F6F2ED"/>
    <SolidColorBrush x:Key="Dim" Color="#8E857B"/>
    <SolidColorBrush x:Key="Panel" Color="#141416"/>
    <SolidColorBrush x:Key="Edge" Color="#38322C"/>
    <FontFamily x:Key="Head">Bahnschrift SemiBold Condensed, Impact, Segoe UI</FontFamily>

    <Style x:Key="Btn" TargetType="Button">
      <Setter Property="Background" Value="#1B1B1E"/>
      <Setter Property="Foreground" Value="#F3EEE8"/>
      <Setter Property="BorderBrush" Value="#FFFFFF"/>
      <Setter Property="BorderThickness" Value="1,1,1,3"/>
      <Setter Property="FontFamily" Value="Bahnschrift SemiBold Condensed, Segoe UI"/>
      <Setter Property="FontSize" Value="15"/>
      <Setter Property="Padding" Value="12,6"/>
      <Setter Property="Margin" Value="0,0,8,8"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Button">
            <Border Background="{TemplateBinding Background}" BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="{TemplateBinding BorderThickness}" Padding="{TemplateBinding Padding}">
              <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
            </Border>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
      <Style.Triggers>
        <Trigger Property="IsMouseOver" Value="True"><Setter Property="Background" Value="#FFFFFF"/><Setter Property="Foreground" Value="#0A0A0A"/></Trigger>
        <Trigger Property="IsPressed" Value="True"><Setter Property="Background" Value="#FF6A00"/><Setter Property="Foreground" Value="#0A0A0A"/></Trigger>
        <Trigger Property="IsEnabled" Value="False"><Setter Property="Opacity" Value="0.35"/></Trigger>
      </Style.Triggers>
    </Style>
    <Style x:Key="OBtn" TargetType="Button" BasedOn="{StaticResource Btn}">
      <Setter Property="BorderBrush" Value="#FF6A00"/>
      <Setter Property="Foreground" Value="#FFD6B8"/>
      <Setter Property="Background" Value="#1A0F06"/>
      <Style.Triggers>
        <Trigger Property="IsMouseOver" Value="True"><Setter Property="Background" Value="#FF6A00"/><Setter Property="Foreground" Value="#0A0A0A"/></Trigger>
        <Trigger Property="IsPressed" Value="True"><Setter Property="Background" Value="#FFFFFF"/><Setter Property="Foreground" Value="#0A0A0A"/></Trigger>
        <Trigger Property="IsEnabled" Value="False"><Setter Property="Opacity" Value="0.35"/></Trigger>
      </Style.Triggers>
    </Style>
    <Style x:Key="Card" TargetType="Button">
      <Setter Property="Background" Value="#141416"/>
      <Setter Property="BorderBrush" Value="#38322C"/>
      <Setter Property="BorderThickness" Value="1,1,1,3"/>
      <Setter Property="Foreground" Value="#F6F2ED"/>
      <Setter Property="Padding" Value="14,10"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="HorizontalContentAlignment" Value="Stretch"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Button">
            <Grid>
              <Border Background="{TemplateBinding Background}" BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="{TemplateBinding BorderThickness}" Padding="{TemplateBinding Padding}">
                <ContentPresenter HorizontalAlignment="Stretch"/>
              </Border>
              <Border x:Name="hover" Background="#FFFFFF" Opacity="0" IsHitTestVisible="False"/>
            </Grid>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="hover" Property="Opacity" Value="0.08"/></Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
    <Style TargetType="ListBox">
      <Setter Property="Background" Value="#0E0E10"/>
      <Setter Property="Foreground" Value="#EEE7DF"/>
      <Setter Property="BorderBrush" Value="#38322C"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="ScrollViewer.HorizontalScrollBarVisibility" Value="Disabled"/>
    </Style>
    <Style TargetType="ListBoxItem">
      <Setter Property="Foreground" Value="#EEE7DF"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="ListBoxItem">
            <Border x:Name="b" Background="Transparent" BorderBrush="Transparent" BorderThickness="3,0,0,0" Padding="8,3">
              <ContentPresenter/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Background" Value="#26221E"/></Trigger>
              <Trigger Property="IsSelected" Value="True"><Setter TargetName="b" Property="Background" Value="#33281F"/><Setter TargetName="b" Property="BorderBrush" Value="#FF6A00"/><Setter Property="Foreground" Value="#FFFFFF"/></Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
    <Style x:Key="Chip" TargetType="ListBoxItem">
      <Setter Property="Foreground" Value="#F3EEE8"/>
      <Setter Property="Margin" Value="0,0,6,6"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="ListBoxItem">
            <Border x:Name="b" Background="#1B1B1E" BorderBrush="#38322C" BorderThickness="1" Padding="9,4">
              <ContentPresenter/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="BorderBrush" Value="#FFFFFF"/></Trigger>
              <Trigger Property="IsSelected" Value="True"><Setter TargetName="b" Property="Background" Value="#FF6A00"/><Setter TargetName="b" Property="BorderBrush" Value="#FF6A00"/><Setter Property="Foreground" Value="#0A0A0A"/></Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
    <Style TargetType="ScrollBar">
      <Setter Property="Width" Value="8"/>
      <Setter Property="MinWidth" Value="8"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="ScrollBar">
            <Grid Background="#101012">
              <Track x:Name="PART_Track" IsDirectionReversed="True">
                <Track.Thumb>
                  <Thumb>
                    <Thumb.Template>
                      <ControlTemplate TargetType="Thumb"><Border Background="#FFFFFF" Opacity="0.55"/></ControlTemplate>
                    </Thumb.Template>
                  </Thumb>
                </Track.Thumb>
              </Track>
            </Grid>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
    <Style x:Key="H" TargetType="TextBlock">
      <Setter Property="FontFamily" Value="Bahnschrift SemiBold Condensed, Impact, Segoe UI"/>
      <Setter Property="FontSize" Value="16"/>
      <Setter Property="Foreground" Value="#FFFFFF"/>
      <Setter Property="Margin" Value="0,0,0,8"/>
    </Style>
  </Window.Resources>

  <Grid>
    <!-- police lights: soft red / blue glow from the top corners -->
    <Rectangle x:Name="GlowR" IsHitTestVisible="False" Opacity="0" VerticalAlignment="Top" Height="320">
      <Rectangle.Fill>
        <RadialGradientBrush Center="0.12,0" GradientOrigin="0.12,0" RadiusX="0.42" RadiusY="1">
          <GradientStop Color="#88FF1E1E" Offset="0"/><GradientStop Color="#00FF1E1E" Offset="1"/>
        </RadialGradientBrush>
      </Rectangle.Fill>
    </Rectangle>
    <Rectangle x:Name="GlowB" IsHitTestVisible="False" Opacity="0" VerticalAlignment="Top" Height="320">
      <Rectangle.Fill>
        <RadialGradientBrush Center="0.88,0" GradientOrigin="0.88,0" RadiusX="0.42" RadiusY="1">
          <GradientStop Color="#882A5CFF" Offset="0"/><GradientStop Color="#002A5CFF" Offset="1"/>
        </RadialGradientBrush>
      </Rectangle.Fill>
    </Rectangle>
    <!-- the light bar -->
    <Grid VerticalAlignment="Top" Height="7" IsHitTestVisible="False" Panel.ZIndex="5">
      <Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition Width="0.25*"/><ColumnDefinition/></Grid.ColumnDefinitions>
      <Rectangle x:Name="LightR" Fill="#FF2020" Opacity="0.15"/>
      <Rectangle x:Name="LightW" Grid.Column="1" Fill="#FFFFFF" Opacity="0.1"/>
      <Rectangle x:Name="LightB" Grid.Column="2" Fill="#2A5CFF" Opacity="0.15"/>
    </Grid>
    <!-- faint grid behind everything -->
    <Rectangle IsHitTestVisible="False" Opacity="0.5">
      <Rectangle.Fill>
        <DrawingBrush TileMode="Tile" Viewport="0,0,32,32" ViewportUnits="Absolute">
          <DrawingBrush.Drawing>
            <GeometryDrawing Brush="#08080A">
              <GeometryDrawing.Pen><Pen Brush="#17171A" Thickness="1"/></GeometryDrawing.Pen>
              <GeometryDrawing.Geometry><RectangleGeometry Rect="0,0,32,32"/></GeometryDrawing.Geometry>
            </GeometryDrawing>
          </DrawingBrush.Drawing>
        </DrawingBrush>
      </Rectangle.Fill>
    </Rectangle>

    <Grid Margin="22,20,22,12">
      <Grid.RowDefinitions>
        <RowDefinition Height="Auto"/>
        <RowDefinition Height="Auto"/>
        <RowDefinition Height="Auto"/>
        <RowDefinition Height="*"/>
        <RowDefinition Height="Auto"/>
      </Grid.RowDefinitions>

      <!-- header: glitch title + backend -->
      <Grid Grid.Row="0">
        <Grid.ColumnDefinitions><ColumnDefinition Width="Auto"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
        <StackPanel>
          <Grid x:Name="TitleBox" Height="80" Width="440" HorizontalAlignment="Left" ClipToBounds="True">
            <TextBlock x:Name="TitleO" Text="THUGBOT" FontFamily="Bahnschrift SemiBold Condensed, Impact" FontSize="76" Foreground="#FF6A00" Opacity="0.9"/>
            <TextBlock x:Name="TitleB" Text="THUGBOT" FontFamily="Bahnschrift SemiBold Condensed, Impact" FontSize="76" Foreground="#FFFFFF" Opacity="0.9"/>
            <TextBlock x:Name="TitleW" Text="THUGBOT" FontFamily="Bahnschrift SemiBold Condensed, Impact" FontSize="76" Foreground="#FFFFFF"/>
            <Rectangle x:Name="Slice1" Height="3" Fill="#FFFFFF" VerticalAlignment="Top" Opacity="0" IsHitTestVisible="False"/>
            <Rectangle x:Name="Slice2" Height="2" Fill="#FF6A00" VerticalAlignment="Top" Opacity="0" IsHitTestVisible="False"/>
          </Grid>
          <StackPanel Orientation="Horizontal" Margin="2,0,0,0">
            <Rectangle Width="26" Height="4" Fill="#FF6A00" Margin="0,0,6,0"/>
            <Rectangle Width="10" Height="4" Fill="#FFFFFF" Margin="0,0,10,0"/>
            <TextBlock x:Name="Sub" Text="HARDLINE // COPS VS CRIMINALS // LAN BOTS" FontFamily="Consolas" FontSize="13" Foreground="#8E857B"/>
            <Button x:Name="BtnGitHub" Style="{StaticResource Btn}" Content="GITHUB" ToolTip="https://github.com/sumemailadress-eng/Battlefield-Hardline-Bots" Padding="10,0" Margin="12,0,0,0" VerticalAlignment="Center"/>
          </StackPanel>
          <TextBlock x:Name="PadHint" Visibility="Collapsed" Foreground="#F2F2F2" TextWrapping="Wrap"/>
          <StackPanel Orientation="Horizontal" Margin="0,12,0,0">
            <Button x:Name="TabServers" Style="{StaticResource OBtn}" Content="SERVERS" Width="120" Padding="0,4" Margin="0,0,8,0"/>
            <Button x:Name="TabMaps" Style="{StaticResource Btn}" Content="MAPS" Width="120" Padding="0,4" Margin="0"/>
          </StackPanel>
        </StackPanel>

        <Border Grid.Column="1" Margin="30,4,0,0" Background="#141416" BorderBrush="#38322C" BorderThickness="1,1,1,3" Padding="14,10" VerticalAlignment="Top">
          <Grid>
            <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
            <DockPanel Margin="0,0,0,8">
              <Button x:Name="BtnBackStop" DockPanel.Dock="Right" Style="{StaticResource Btn}" Content="STOP BACKEND" Margin="8,0,0,0" Padding="10,3" FontSize="13"/>
              <Button x:Name="BtnBackStart" DockPanel.Dock="Right" Style="{StaticResource OBtn}" Content="START BACKEND" Margin="0" Padding="12,3" FontSize="13"/>
              <TextBlock Text="BACKEND" Style="{StaticResource H}" Margin="0" VerticalAlignment="Center"/>
            </DockPanel>
            <UniformGrid Grid.Row="1" Columns="4">
              <StackPanel Orientation="Horizontal" Margin="0,0,10,0"><Ellipse x:Name="DotMysql" Width="10" Height="10" Fill="#3A1A0A" Margin="0,0,8,0"/><StackPanel><TextBlock Text="MYSQL" FontSize="13" Foreground="#F6F2ED"/><TextBlock x:Name="TxtMysql" Text="OFF" FontFamily="Consolas" FontSize="11" Foreground="#8E857B"/></StackPanel></StackPanel>
              <StackPanel Orientation="Horizontal" Margin="0,0,10,0"><Ellipse x:Name="DotWeb" Width="10" Height="10" Fill="#3A1A0A" Margin="0,0,8,0"/><StackPanel><TextBlock Text="WEB SERVER" FontSize="13" Foreground="#F6F2ED"/><TextBlock x:Name="TxtWeb" Text="OFF" FontFamily="Consolas" FontSize="11" Foreground="#8E857B"/></StackPanel></StackPanel>
              <StackPanel Orientation="Horizontal" Margin="0,0,10,0"><Ellipse x:Name="DotRedir" Width="10" Height="10" Fill="#3A1A0A" Margin="0,0,8,0"/><StackPanel><TextBlock Text="REDIRECTOR" FontSize="13" Foreground="#F6F2ED"/><TextBlock x:Name="TxtRedir" Text="OFF" FontFamily="Consolas" FontSize="11" Foreground="#8E857B"/></StackPanel></StackPanel>
              <StackPanel Orientation="Horizontal"><Ellipse x:Name="DotEmu" Width="10" Height="10" Fill="#3A1A0A" Margin="0,0,8,0"/><StackPanel><TextBlock Text="HARDLINE EMU" FontSize="13" Foreground="#F6F2ED"/><TextBlock x:Name="TxtEmu" Text="OFF" FontFamily="Consolas" FontSize="11" Foreground="#8E857B"/></StackPanel></StackPanel>
            </UniformGrid>
          </Grid>
        </Border>
      </Grid>

      <Grid x:Name="PageServers" Grid.Row="1" Grid.RowSpan="3">
      <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="*"/></Grid.RowDefinitions>
      <!-- server cards -->
      <Grid Grid.Row="0" Margin="0,16,0,0">
        <Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition/><ColumnDefinition/><ColumnDefinition/></Grid.ColumnDefinitions>
        %CARDS%
      </Grid>

      <Rectangle Grid.Row="1" Height="2" Margin="0,14,0,14">
        <Rectangle.Fill>
          <LinearGradientBrush StartPoint="0,0" EndPoint="1,0">
            <GradientStop Color="#FF6A00" Offset="0"/><GradientStop Color="#FF6A00" Offset="0.18"/>
            <GradientStop Color="#00000000" Offset="0.181"/><GradientStop Color="#00000000" Offset="0.2"/>
            <GradientStop Color="#FFFFFF" Offset="0.201"/><GradientStop Color="#00FFFFFF" Offset="1"/>
          </LinearGradientBrush>
        </Rectangle.Fill>
      </Rectangle>

      <!-- selected server -->
      <Grid Grid.Row="2">
        <Grid.ColumnDefinitions><ColumnDefinition Width="330"/><ColumnDefinition Width="*"/><ColumnDefinition Width="380"/></Grid.ColumnDefinitions>

        <!-- control column -->
        <Border Background="#141416" BorderBrush="#38322C" BorderThickness="1" Margin="0,0,14,0">
          <ScrollViewer VerticalScrollBarVisibility="Auto" HorizontalScrollBarVisibility="Disabled">
          <StackPanel>
            <Grid Height="104" ClipToBounds="True">
              <Image x:Name="SelImg" Stretch="UniformToFill"/>
              <Rectangle>
                <Rectangle.Fill>
                  <LinearGradientBrush StartPoint="0,0" EndPoint="0,1">
                    <GradientStop Color="#20141416" Offset="0"/><GradientStop Color="#90141416" Offset="0.55"/><GradientStop Color="#FF141416" Offset="1"/>
                  </LinearGradientBrush>
                </Rectangle.Fill>
              </Rectangle>
              <Rectangle Width="70" Height="3" Fill="#FF6A00" HorizontalAlignment="Left" VerticalAlignment="Top"/>
              <Rectangle Width="24" Height="3" Fill="#FFFFFF" HorizontalAlignment="Left" VerticalAlignment="Top" Margin="74,0,0,0"/>
              <StackPanel VerticalAlignment="Bottom" Margin="16,0,16,6">
                <TextBlock x:Name="SelTitle" Text="SERVER 1" FontFamily="Bahnschrift SemiBold Condensed, Impact" FontSize="30" Foreground="#FFFFFF"/>
                <TextBlock x:Name="SelMap" Text="" FontSize="13" Foreground="#FFB27A" TextTrimming="CharacterEllipsis"/>
              </StackPanel>
            </Grid>
            <StackPanel Margin="16,8,16,12">
            <TextBlock x:Name="SelName" Text="" FontSize="12" Foreground="#8E857B" TextTrimming="CharacterEllipsis"/>
            <TextBlock x:Name="SelPorts" Text="" FontFamily="Consolas" FontSize="11" Foreground="#8E857B" Margin="0,2,0,8"/>
            <TextBlock x:Name="SelStatus" Text="OFFLINE" FontFamily="Consolas" FontSize="13" Foreground="#8E857B" TextWrapping="Wrap" Margin="0,0,0,12"/>

            <CheckBox x:Name="ChkAutoBots" Content="Auto bot count by mode" Foreground="#EEEEEE" Margin="0,0,0,6" ToolTip="Follows mode changes during play. +/- edits the current mode on a live server or the first mode when offline. Manual counts apply on restart."/>
            <TextBlock x:Name="BotsCaption" TextWrapping="Wrap" Text="BOTS ON START" Style="{StaticResource H}" FontSize="13"/>
            <StackPanel Orientation="Horizontal" Margin="0,0,0,10">
              <Button x:Name="BtnBotsDn" Style="{StaticResource Btn}" Content="-" Width="34" Padding="0,4"/>
              <Border BorderBrush="#38322C" BorderThickness="1" Width="64" Height="32" Margin="0,0,8,8" Background="#0E0E10">
                <TextBlock x:Name="TxtBots" Text="63" FontFamily="Consolas" FontSize="18" Foreground="#FF6A00" HorizontalAlignment="Center" VerticalAlignment="Center"/>
              </Border>
              <Button x:Name="BtnBotsUp" Style="{StaticResource Btn}" Content="+" Width="34" Padding="0,4"/>
              <Button x:Name="BtnBotsOn" Style="{StaticResource Btn}" Content="THUGBOT: ON" Width="128"/>
            </StackPanel>

            <TextBlock Text="TICKETS (NEXT SERVER START)" Style="{StaticResource H}"/>
            <StackPanel Orientation="Horizontal" Margin="0,0,0,10" ToolTip="Conquest Large ticket target. Other modes scale their own default by the same percentage. Right-click changes the target by 500.">
              <Button x:Name="BtnTixDn" Style="{StaticResource Btn}" Content="-" Width="34" Padding="0,4"/>
              <Border BorderBrush="#38322C" BorderThickness="1" Width="64" Height="32" Margin="0,0,8,8" Background="#0E0E10">
                <TextBlock x:Name="TxtTix" Text="1000" FontFamily="Consolas" FontSize="18" Foreground="#FF6A00" HorizontalAlignment="Center" VerticalAlignment="Center"/>
              </Border>
              <Button x:Name="BtnTixUp" Style="{StaticResource Btn}" Content="+" Width="34" Padding="0,4"/>
            </StackPanel>

            <CheckBox x:Name="ChkTicketUnranked" Content="Use Unranked ticket range" Foreground="#EEEEEE" Margin="0,0,0,8" ToolTip="Use Unranked for this instance at its next start. Ranked clamps the ticket multiplier to at least 75%."/>
            <TextBlock x:Name="TicketScale" Foreground="#C0C0C0" TextWrapping="Wrap" Margin="0,0,0,8"/>
            <TextBlock Text="SERVER" Style="{StaticResource H}"/>
            <UniformGrid Columns="2">
              <Button x:Name="BtnStart" Style="{StaticResource OBtn}" Content="START SERVER"/>
              <Button x:Name="BtnStop" Style="{StaticResource Btn}" Content="STOP SERVER"/>
              <Button x:Name="BtnRestart" Style="{StaticResource Btn}" Content="RESTART SERVER"/>
              <Button x:Name="BtnRound" Style="{StaticResource Btn}" Content="RESTART ROUND"/>
              <Button x:Name="BtnNext" Style="{StaticResource Btn}" Content="NEXT MAP"/>
              <Button x:Name="BtnVeh" Style="{StaticResource Btn}" Content="VEHICLES: OFF"/>
            </UniformGrid>

            <TextBlock Text="BOTS (ALL SERVERS)" Style="{StaticResource H}" Margin="0,8,0,4"/>
            <UniformGrid Columns="3">
              <Button x:Name="BtnDiff" Style="{StaticResource Btn}" Content="DIFFICULTY: HARD" ToolTip="Click for the next level: easy, normal, hard, veteran, elite"/>
              <Button x:Name="BtnAimLearn" Style="{StaticResource Btn}" Content="AIM LEARNING: ON" ToolTip="Bots tune their aim from what they hit, and keep it between rounds"/>
              <Button x:Name="BtnAimMax" Style="{StaticResource Btn}" Content="LEARN LIMIT: 100%" ToolTip="How far aim learning may go: 0, 25, 50, 75 or 100%. Difficulty limits it as well"/>
              <Button x:Name="BtnBotChat" Style="{StaticResource Btn}" Content="BOT CHAT" ToolTip="Team chat for bot requests, support and objectives"/>
              <Button x:Name="BtnBanter" Style="{StaticResource Btn}" Content="BOT BANTER" ToolTip="Occasional all-chat replies between opposing bots after a confirmed kill. Requires Bot Chat."/>
              <Button x:Name="BtnVehDmg" Style="{StaticResource Btn}" Content="VEHICLE DMG: 100%" ToolTip="Damage bots in vehicles (their guns, running you over) do to human players: 0, 25, 50, 100, 200, 300 or 400%"/>
            </UniformGrid>

            <TextBlock Text="PROFILE" Style="{StaticResource H}" Margin="0,10,0,6"/>
            <Grid Margin="0,0,0,4">
              <Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="*"/><ColumnDefinition Width="Auto"/></Grid.ColumnDefinitions>
              <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
              <TextBlock Text="USER" FontFamily="Consolas" FontSize="11" Foreground="#8A8A8A" Margin="0,0,0,2"/>
              <TextBlock Grid.Column="1" Text="PASSWORD" FontFamily="Consolas" FontSize="11" Foreground="#8A8A8A" Margin="6,0,0,2"/>
              <TextBox x:Name="TxtProfUser" Grid.Row="1" Height="30" FontFamily="Consolas" FontSize="14" Background="#0B0B0B" Foreground="#F2F2F2" CaretBrush="#FF3B3B" BorderBrush="#3A3A3A" Padding="4,4"/>
              <PasswordBox x:Name="TxtProfPass" Grid.Row="1" Grid.Column="1" Height="30" FontSize="14" Background="#0B0B0B" Foreground="#F2F2F2" CaretBrush="#FF3B3B" BorderBrush="#3A3A3A" Padding="4,4" Margin="6,0,0,0"/>
              <Button x:Name="BtnProfSave" Grid.Row="1" Grid.Column="2" Style="{StaticResource Btn}" Content="LOG IN" Width="80" Padding="0,4" Margin="6,0,0,0"/>
            </Grid>
            <TextBlock x:Name="TxtProfState" FontFamily="Consolas" FontSize="11" Foreground="#8A8A8A" TextWrapping="Wrap" Margin="0,0,0,10"/>

            <TextBlock Text="TOOLS" Style="{StaticResource H}"/>
            <Button x:Name="BtnTraining" Style="{StaticResource OBtn}" Content="TRAINING CENTRE" FontSize="12" Padding="4,5" ToolTip="Run several isolated Hardline maps and compare navigation results"/>
            <UniformGrid Columns="3">
              <Button x:Name="BtnLearned" Style="{StaticResource Btn}" Content="LEARNED MAP" FontSize="12" Padding="4,5"/>
              <Button x:Name="Btn3D" Style="{StaticResource Btn}" Content="3D MAP" FontSize="12" Padding="4,5"/>
              <Button x:Name="BtnClassic" Style="{StaticResource Btn}" Content="OLD PANEL" FontSize="12" Padding="4,5"/>
            </UniformGrid>
            <UniformGrid Columns="2">
              <Button x:Name="BtnCheckUpd" Style="{StaticResource Btn}" Content="CHECK FOR UPDATE" FontSize="12" Padding="4,5" ToolTip="Compare this copy with the newest release on GitHub"/>
              <Button x:Name="BtnUpdate" Style="{StaticResource OBtn}" Content="UPDATE" FontSize="12" Padding="4,5" IsEnabled="False" ToolTip="Download and install the newest release. Your settings, learned routes and logs are kept; the old files are backed up"/>
            </UniformGrid>
            </StackPanel>
          </StackPanel>
          </ScrollViewer>
        </Border>

        <!-- this server's map list -->
        <Border Grid.Column="1" Background="#141416" BorderBrush="#38322C" BorderThickness="1" Padding="16,12" Margin="0,0,14,0">
          <Grid>
            <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
            <DockPanel Margin="0,0,0,8">
              <TextBlock x:Name="RotCount" DockPanel.Dock="Right" FontFamily="Consolas" FontSize="12" Foreground="#8E857B" VerticalAlignment="Center"/>
              <TextBlock x:Name="RotTitle" Text="MAP LIST // SERVER 1" Style="{StaticResource H}" Margin="0"/>
            </DockPanel>
            <ListBox x:Name="LstRot" Grid.Row="1" FontFamily="Consolas" FontSize="13"/>
            <StackPanel Grid.Row="2" Margin="0,10,0,0">
              <WrapPanel>
                <Button x:Name="BtnPlay" Style="{StaticResource OBtn}" Content="PLAY SELECTED NOW"/>
                <Button x:Name="BtnUp" Style="{StaticResource Btn}" Content="UP" Width="54"/>
                <Button x:Name="BtnDown" Style="{StaticResource Btn}" Content="DOWN" Width="64"/>
                <Button x:Name="BtnRowMode" Style="{StaticResource Btn}" Content="CHANGE MODE" ToolTip="Set the selected rotation entry to the mode chosen on the right"/>
                <Button x:Name="BtnRemove" Style="{StaticResource Btn}" Content="REMOVE"/>
              </WrapPanel>
              <TextBlock Text="Rotation changes apply to the running server and save for the next start." FontSize="11" Foreground="#8E857B" TextWrapping="Wrap"/>
            </StackPanel>
          </Grid>
        </Border>

        <!-- add maps -->
        <Border Grid.Column="2" Background="#141416" BorderBrush="#38322C" BorderThickness="1" Padding="16,12">
          <Grid>
            <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
            <TextBlock Text="ADD MAPS" Style="{StaticResource H}"/>
            <ListBox x:Name="LstMaps" Grid.Row="1" FontSize="13" SelectionMode="Extended"/>
            <DockPanel Grid.Row="2" Margin="0,8,0,0">
              <TextBlock Text="MODE" Style="{StaticResource H}" FontSize="13" VerticalAlignment="Center" Margin="0,0,8,0"/>
              <ComboBox x:Name="LstModes" Height="30" FontSize="13"
                        AutomationProperties.Name="Game mode" ToolTip="A star marks modes where bots play the objective"/>
            </DockPanel>
            <UniformGrid Grid.Row="3" Columns="3" Margin="0,8,0,0">
              <Button x:Name="BtnAdd" Style="{StaticResource OBtn}" Content="ADD SELECTED" FontSize="12" Padding="2,6" Margin="0,0,4,0"/>
              <Button x:Name="BtnAllMode" Style="{StaticResource Btn}" Content="SET LIST MODE" FontSize="12" Padding="2,6" Margin="0,0,4,0"
                      ToolTip="Set supported entries in the rotation to this mode"/>
              <Button x:Name="BtnFill" Style="{StaticResource Btn}" Content="FILL ROTATION" FontSize="12" Padding="2,6" Margin="0"
                      ToolTip="Replace the rotation with installed maps that support this mode"/>
            </UniformGrid>
          </Grid>
        </Border>
      </Grid>

      </Grid>

      <!-- maps page: 3D map and learned maps in a WebView2 -->
      <Grid x:Name="PageMaps" Grid.Row="1" Grid.RowSpan="3" Margin="0,16,0,0" Visibility="Collapsed">
        <Grid.ColumnDefinitions><ColumnDefinition Width="280"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
        <Border Background="#141416" BorderBrush="#38322C" BorderThickness="1" Padding="14,12" Margin="0,0,14,0">
          <Grid>
            <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
            <TextBlock Text="3D MAP" Style="{StaticResource H}"/>
            <Button Grid.Row="1" x:Name="BtnShow3D" Style="{StaticResource OBtn}" Content="3D MAP / ROUTE EDITOR" Margin="0,0,0,14"/>
            <TextBlock Grid.Row="2" Text="LEARNED MAPS" Style="{StaticResource H}"/>
            <ListBox Grid.Row="3" x:Name="LstReports" FontSize="13"/>
            <WrapPanel Grid.Row="4" Margin="0,10,0,0">
              <Button x:Name="BtnMapReload" Style="{StaticResource Btn}" Content="RELOAD" FontSize="13"/>
              <Button x:Name="BtnMapBrowser" Style="{StaticResource Btn}" Content="OPEN IN BROWSER" FontSize="13"/>
            </WrapPanel>
          </Grid>
        </Border>
        <Border Grid.Column="1" Background="#0E0E10" BorderBrush="#38322C" BorderThickness="1">
          <Grid x:Name="WebHost">
            <TextBlock x:Name="WebMsg" Text="Pick the 3D map or a learned map on the left." Foreground="#8E857B" FontSize="15" HorizontalAlignment="Center" VerticalAlignment="Center" TextWrapping="Wrap" TextAlignment="Center" Margin="40"/>
          </Grid>
        </Border>
      </Grid>

      <!-- log -->
      <Border Grid.Row="4" Margin="0,12,0,0" BorderBrush="#38322C" BorderThickness="0,1,0,0" Padding="0,8,0,0">
        <DockPanel>
          <TextBlock DockPanel.Dock="Left" Text="&gt;_" FontFamily="Consolas" FontSize="13" Foreground="#FF6A00" Margin="0,0,10,0"/>
          <TextBlock x:Name="Log" FontFamily="Consolas" FontSize="12" Foreground="#CFC4B7" TextWrapping="Wrap"/>
        </DockPanel>
      </Border>
    </Grid>

    <!-- scanlines over everything -->
    <Rectangle IsHitTestVisible="False" Opacity="0.35">
      <Rectangle.Fill>
        <LinearGradientBrush StartPoint="0,0" EndPoint="0,3" MappingMode="Absolute" SpreadMethod="Repeat">
          <GradientStop Color="#00000000" Offset="0"/><GradientStop Color="#00000000" Offset="0.5"/>
          <GradientStop Color="#40000000" Offset="0.5"/><GradientStop Color="#40000000" Offset="1"/>
        </LinearGradientBrush>
      </Rectangle.Fill>
    </Rectangle>
  </Grid>
</Window>
'@
$xamlText = $xamlText.Replace('%CARDS%', $cardXaml)

if ($env:THUGBOT_LAUNCHER_TEST) {
    # self-check: parse the window (no Show), read every server, start nothing
    $w = [Windows.Markup.XamlReader]::Parse($xamlText)
    "window: ok ($($w.Title))"
    "paths: server=$server emu=$emuDir xampp=$xampp redirector=$redirDir client=$clientDir"
    foreach ($k in $services.Keys) { "service $($services[$k].Name): $(if (Svc-Running $k) { 'running' } else { 'off' })" }
    $procs = Get-ServerProcs
    foreach ($n in 1..4) {
        $s = $srv[$n]; $rows = @(if (Test-Path $s.MapList) { Get-Content $s.MapList | Where-Object { $_.Trim() } })
        "server ${n}: '$($s.Name)' game $($s.GamePort) rcon $($s.RconPort) login $($s.Login) pid $(Find-ServerPid $s $procs) maps $($rows.Count) first '$(if ($rows.Count) { $rows[0] })'"
    }
    "map pictures: $($thumbFiles.Count) found, missing for: $(@($mapCodes | Where-Object { -not $thumbFiles[$_.ToLower()] }) -join ', ')"
    "webview2 lib: $(Test-Path (Join-Path $libDir 'Microsoft.Web.WebView2.Wpf.dll'))   3d map: $(Test-Path (Join-Path $map3dDir 'server.js'))   learned maps: $(@(Get-ChildItem $reportDir -Filter *.html -ErrorAction SilentlyContinue).Count)"
    "useout: $(Test-Path (Join-Path $PSScriptRoot 'Thugbot-UseOut.txt'))   bfhlan handler: $(Test-Path 'Registry::HKEY_CLASSES_ROOT\bfhlan')"
    return
}

try { $win = [Windows.Markup.XamlReader]::Parse($xamlText) } catch { Write-Host "Thugbot Launcher: the window could not be built: $($_.Exception.Message)"; exit 1 }
function Find-Ctl([string]$name) { $win.FindName($name) }
$ui = @{}
foreach ($nm in 'GlowR', 'GlowB', 'LightR', 'LightW', 'LightB', 'TitleBox', 'TitleO', 'TitleB', 'TitleW', 'Slice1', 'Slice2', 'Sub', 'BtnBackStart', 'BtnBackStop', 'DotMysql', 'TxtMysql', 'DotWeb', 'TxtWeb', 'DotRedir', 'TxtRedir', 'DotEmu', 'TxtEmu',
    'SelTitle', 'SelMap', 'SelImg', 'SelName', 'SelPorts', 'SelStatus', 'BtnBotsDn', 'BtnBotsUp', 'TxtBots', 'ChkAutoBots', 'BotsCaption', 'BtnTixDn', 'BtnTixUp', 'TxtTix', 'ChkTicketUnranked', 'TicketScale','BtnBotsOn', 'BtnStart', 'BtnStop', 'BtnRestart', 'BtnRound', 'BtnNext', 'BtnVeh', 'BtnDiff', 'BtnAimLearn', 'BtnAimMax', 'BtnVehDmg', 'BtnBotChat', 'BtnBanter',
    'TxtProfUser', 'TxtProfPass', 'BtnProfSave', 'TxtProfState', 'BtnTraining', 'BtnLearned', 'Btn3D', 'BtnClassic', 'BtnCheckUpd', 'BtnUpdate', 'RotCount', 'RotTitle', 'LstRot', 'BtnPlay', 'BtnUp', 'BtnDown', 'BtnRowMode', 'BtnRemove', 'LstMaps', 'LstModes',
    'BtnGitHub', 'BtnAdd', 'BtnAllMode', 'BtnFill', 'Log', 'TabServers', 'TabMaps', 'PageServers', 'PageMaps', 'BtnShow3D', 'LstReports', 'BtnMapReload', 'BtnMapBrowser', 'WebHost', 'WebMsg') { $ui[$nm] = Find-Ctl $nm }
foreach ($n in 1..4) { foreach ($p in 'Card', 'CardImg', 'CardState', 'CardName', 'CardMap', 'CardPlayers', 'CardJoin') { $ui["$p$n"] = Find-Ctl "$p$n" } }

function Brush([string]$hex) { $b = New-Object Windows.Media.SolidColorBrush ([Windows.Media.ColorConverter]::ConvertFromString($hex)); $b.Freeze(); $b }
$cWhite = Brush '#FFFFFF'; $cOrange = Brush '#FF6A00'; $cDim = Brush '#8E857B'; $cTxt = Brush '#F6F2ED'; $cEdge = Brush '#38322C'; $cOffDot = Brush '#3A1A0A'; $cRed = Brush '#FF3B3B'; $cDark = Brush '#0B0B0D'

# ---------------------------------------------------------------- map pictures
# Battlelog's own Hardline map pictures, already in BF-Portable's web folder (htdocs\bfh\img\maps) -
# no internet needed. A map without a picture just shows the dark box.
$thumbCache = @{}
function Get-Thumb($code) {
    $k = ([string]$code).ToLower()
    if ($thumbCache.ContainsKey($k)) { return $thumbCache[$k] }
    $img = $null
    if ($thumbFiles[$k]) {
        try {
            $img = New-Object Windows.Media.Imaging.BitmapImage
            $img.BeginInit(); $img.UriSource = New-Object Uri ($thumbFiles[$k]); $img.CacheOption = [Windows.Media.Imaging.BitmapCacheOption]::OnLoad
            $img.DecodePixelWidth = 335; $img.EndInit(); $img.Freeze()
        } catch { $img = $null }
    }
    $thumbCache[$k] = $img
    return $img
}
# a list row: the map's picture, then the text
function Map-Item($code, [string]$text, [int]$height = 36) {
    $sp = New-Object Windows.Controls.StackPanel; $sp.Orientation = [Windows.Controls.Orientation]::Horizontal
    $b = New-Object Windows.Controls.Border
    $b.Width = if ($height -eq 36) { 76 } else { 54 }; $b.Height = $height; $b.Margin = [Windows.Thickness]::new(0, 2, 10, 2); $b.BorderThickness = [Windows.Thickness]::new(0, 0, 0, 2)
    $b.BorderBrush = $cWhite; $b.Background = $cDark
    $t = Get-Thumb $code
    if ($t) { $im = New-Object Windows.Controls.Image; $im.Source = $t; $im.Stretch = [Windows.Media.Stretch]::UniformToFill; $im.ClipToBounds = $true; $b.Child = $im }
    $tb = New-Object Windows.Controls.TextBlock; $tb.Text = $text; $tb.VerticalAlignment = [Windows.VerticalAlignment]::Center
    [void]$sp.Children.Add($b); [void]$sp.Children.Add($tb)
    return $sp
}

$logLines = New-Object Collections.Generic.List[string]
function Say([string]$t) {
    $logLines.Add("$(Get-Date -Format HH:mm:ss)  $t"); while ($logLines.Count -gt 3) { $logLines.RemoveAt(0) }
    $ui.Log.Text = ($logLines -join "`n")
    Pump
}
# lets the window redraw during a longer step (the log line shows before the wait)
function Pump { try { $win.Dispatcher.Invoke([Action] {}, [Windows.Threading.DispatcherPriority]::Background) } catch {} }
function Wait-Ms([int]$ms) { $end = (Get-Date).AddMilliseconds($ms); while ((Get-Date) -lt $end) { Pump; Start-Sleep -Milliseconds 50 } }
# one button action at a time (the waits keep the window drawing, so a second click could start a second action)
$script:busy = $false
function Safe([scriptblock]$b) {
    if ($script:busy) { Say 'Busy - one moment...'; return }
    $script:busy = $true
    try { & $b } catch { Say "Error: $($_.Exception.Message)" } finally { $script:busy = $false }
}

# ---------------------------------------------------------------- backend
function Start-Svc([string]$key) {
    if (Svc-Running $key) { return $true }
    switch ($key) {
        'mysql' {
            # Never start mysqld hidden: with no console its log lines get written into the privilege tables and corrupt them.
            # Start-MySQL-Safe.ps1 checks/repairs the system tables, then starts it via xampp\mysql_start.bat in its own window.
            Say 'Checking and starting MySQL...'
            $p = Start-Process -FilePath 'powershell.exe' -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + (Join-Path $PSScriptRoot 'Start-MySQL-Safe.ps1') + '"'), '-Portable', ('"' + $Portable + '"') -WindowStyle Hidden -PassThru
            for ($i = 0; $i -lt 150; $i++) { Wait-Ms 400; if ($p.HasExited) { break } }
            if (Port-Open 3306) { return $true }
            Say 'MySQL did not come up (see xampp\mysql\data\mysql_error.log).'; return $false
        }
        'web' {
            $exe = Join-Path $xampp 'apache\bin\httpd.exe'
            if (-not (Test-Path $exe)) { Say "Apache not found: $exe"; return $false }
            Say 'Starting the web server...'
            Start-Process -FilePath $exe -WorkingDirectory $xampp -WindowStyle Hidden | Out-Null
            Wait-Ms 1200; return (Svc-Running 'web')
        }
        'redir' {
            $exe = Join-Path $redirDir 'gosredirector.ea.com.exe'
            if (-not (Test-Path $exe)) { Say "Redirector not found: $exe"; return $false }
            Say 'Starting the redirector...'
            # same as Redirector\Redirector.cmd
            try { Start-Process -FilePath $exe -ArgumentList '/console' -WorkingDirectory $redirDir -WindowStyle Minimized | Out-Null }
            catch { Start-Process -FilePath $exe -ArgumentList '/console' -WorkingDirectory $redirDir -WindowStyle Minimized -Verb RunAs | Out-Null }
            Wait-Ms 1200; return (Svc-Running 'redir')
        }
        'emu' {
            $exe = Join-Path $emuDir 'BlazeServerH.exe'
            if (-not (Test-Path $exe)) { Say "Hardline emulator not found: $exe"; return $false }
            Say 'Starting the Hardline emulator...'
            Start-Process -FilePath $exe -WorkingDirectory $emuDir -WindowStyle Minimized | Out-Null
            Wait-Ms 3000; return (Svc-Running 'emu')
        }
    }
    return $false
}
# order matters: the emulator and the web server need the database
function Start-Backend {
    foreach ($k in 'mysql', 'web', 'redir', 'emu') {
        if (-not (Start-Svc $k)) { Say "$($services[$k].Name) did not start - the rest of the backend was not started."; Update-Services; return $false }
        Update-Services
    }
    return $true
}
function Stop-Backend {
    if (Get-ServerProcs) { Say 'Stop the Hardline servers first (they need the backend).'; return }
    foreach ($k in 'emu', 'redir', 'web') { Get-Process $services[$k].Proc -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue }
    # MySQL gets a clean shutdown: killing it leaves its tables half-written
    $adm = Join-Path $xampp 'mysql\bin\mysqladmin.exe'
    if ((Svc-Running 'mysql') -and (Test-Path $adm)) { & $adm -u root shutdown 2>$null; for ($i = 0; $i -lt 40 -and (Svc-Running 'mysql'); $i++) { Wait-Ms 250 } }
    Wait-Ms 800; Update-Services; Say 'Backend stopped.'
}
function Update-Services {
    $map = @{ mysql = @('DotMysql', 'TxtMysql'); web = @('DotWeb', 'TxtWeb'); redir = @('DotRedir', 'TxtRedir'); emu = @('DotEmu', 'TxtEmu') }
    foreach ($k in $map.Keys) {
        $on = Svc-Running $k
        $ui[$map[$k][0]].Fill = $(if ($on) { $cWhite } else { $cOffDot })
        $ui[$map[$k][1]].Text = $(if ($on) { 'ONLINE' } else { 'OFF' })
        $ui[$map[$k][1]].Foreground = $(if ($on) { $cWhite } else { $cDim })
    }
}

# ---------------------------------------------------------------- servers
$sel = [int]$set.Selected; if ($sel -lt 1 -or $sel -gt 4) { $sel = 1 }
function Cur-Srv { $srv[$script:sel] }

function Read-Rows($s) {
    if (-not (Test-Path $s.MapList)) { return , @() }
    $rows = @()
    foreach ($l in Get-Content $s.MapList) { $p = $l.Trim() -split '\s+'; if ($p.Count -ge 2 -and $p[0]) { $rows += , @($p[0], $p[1], $(if ($p.Count -ge 3) { $p[2] } else { '1' })) } }
    return , $rows
}
# SpawnCount is set at process creation. Always resolve against the first
# saved rotation entry, even when the current live round is a later entry.
$modeBotDefaults = @{
    Hostage0=9; Hit0=9; SquadHeist0=9
    TurfWarSmall0=31; Hotwire0=31; CashGrab0=31; CaptureTheFlag0=31
    TurfWarLarge0=63; TeamDeathMatch0=63; Heist0=63; BloodMoney0=63
}
function Get-StartMode($s) {
    $rows = Read-Rows $s
    if (!$rows.Count) { return '' }
    $code = [string]$rows[0][1]
    if ($hardlineModes.Contains($code)) { return $hardlineModes[$code][0] }
    return $code
}
function Get-BotKey([int]$n, [string]$mode) {
    if ($set["AutoBots$n"] -eq '1' -and $modeBotDefaults.ContainsKey($mode)) {
        return "ModeBots$n$mode"
    }
    return "Bots$n"
}
function Get-StartBots([int]$n, [string]$mode) {
    $key = Get-BotKey $n $mode
    $val = 0
    if ([int]::TryParse([string]$set[$key], [ref]$val)) {
        return [Math]::Max(0, [Math]::Min(63, $val))
    }
    if ($key -ne "Bots$n") { return $modeBotDefaults[$mode] }
    return 63
}
function Get-EditMode($s) {
    if ($set["AutoBots$($s.N)"] -eq '1' -and $s.State -eq 'live' -and $s.Info) {
        $code = [string]$s.Info[4]
        if ($hardlineModes.Contains($code)) { return $hardlineModes[$code][0] }
        return $code
    }
    return Get-StartMode $s
}
function Write-BotProfile($s) {
    $n = $s.N
    $path = Join-Path $server "Thugbot_population.$($s.GamePort).ini"
    if ($set["AutoBots$n"] -ne '1' -or $set["BotsOn$n"] -ne '1') {
        [IO.File]::Delete($path)
        return
    }
    $lines = foreach ($mode in $modeBotDefaults.Keys | Sort-Object) {
        "$mode=$(Get-StartBots $n $mode)"
    }
    $bytes = [Text.Encoding]::ASCII.GetBytes(($lines -join [Environment]::NewLine) + [Environment]::NewLine)
    Write-MapFile $path $bytes
}
function Change-Bots([int]$delta) {
    $n = $script:sel
    $mode = Get-EditMode $srv[$n]
    $key = Get-BotKey $n $mode
    $v = [Math]::Max(0, [Math]::Min(63, (Get-StartBots $n $mode) + $delta))
    $set[$key] = "$v"
    Write-BotProfile $srv[$n]
    Save-Settings
    Update-Selected
}

function Get-RotationKey($rows) {
    ($rows | ForEach-Object { $_ -join ' ' }) -join '|'
}
function Read-Rotation($s) {
    if ($s.State -eq 'starting') { throw "Server $($s.N) is still starting." }
    if ($s.State -ne 'live') { return , (Read-Rows $s) }
    $reply = Invoke-Rcon $s @(, @('mapList.list'))
    if (-not $reply) { throw "Server $($s.N) did not answer the rotation request." }
    return , (ConvertFrom-HardlineRotation $reply[0])
}
function Write-MapFile([string]$path, [byte[]]$contents) {
    $dir = Split-Path -Parent $path
    [void][IO.Directory]::CreateDirectory($dir)
    $temp = Join-Path $dir ('Thugbot-MapList-' + [guid]::NewGuid().ToString('N') + '.tmp')
    try {
        [IO.File]::WriteAllBytes($temp, $contents)
        if ([IO.File]::Exists($path)) { [IO.File]::Replace($temp, $path, [NullString]::Value) }
        else { [IO.File]::Move($temp, $path) }
    } finally { [IO.File]::Delete($temp) }
}
function Write-Rows($s, $rows) {
    if (-not $rows.Count) { throw 'A server needs at least one map.' }
    $old = if (Test-Path -LiteralPath $s.MapList) { , [IO.File]::ReadAllBytes($s.MapList) }
    $lines = @(foreach ($r in $rows) { $r -join ' ' })
    $nl = [Environment]::NewLine
    Write-MapFile $s.MapList ([Text.Encoding]::ASCII.GetBytes(($lines -join $nl) + $nl))
    if ($s.State -ne 'live') { return }

    try {
        $reload = Invoke-Rcon $s @(, @('mapList.load'))
        if (-not $reload -or $reload[0][0] -ne 'OK') { throw "Server $($s.N) rejected the rotation reload." }
        if ((Get-RotationKey (Read-Rotation $s)) -ne (Get-RotationKey $rows)) {
            throw "Server $($s.N) did not accept every map and mode."
        }
    } catch {
        if ($null -ne $old) { Write-MapFile $s.MapList $old } else { [IO.File]::Delete($s.MapList) }
        Invoke-Rcon $s @(, @('mapList.load')) | Out-Null
        throw
    }

    # Hardline resets rotation indices on load. Queue the entry after the map actually in play.
    $info = Invoke-Rcon $s @(, @('serverInfo'))
    if ($info -and $info[0][0] -eq 'OK') {
        for ($i = 0; $i -lt $rows.Count; $i++) {
            if ($rows[$i][0] -eq $info[0][5] -and $rows[$i][1] -eq $info[0][4]) {
                $next = ($i + 1) % $rows.Count
                $queued = Invoke-Rcon $s @(, @('mapList.setNextMapIndex', "$next"))
                if (-not $queued -or $queued[0][0] -ne 'OK') { Say 'Rotation saved. The server did not confirm the next map.' }
                break
            }
        }
    }
}

function Refresh-Servers {
    $procs = Get-ServerProcs
    foreach ($n in 1..4) {
        $s = $srv[$n]
        $s.Pid = Find-ServerPid $s $procs
        $s.Info = $null
        $s.SpawnBots = 0
        $s.MapList = $s.StartupMapList
        $s.RconPort = $s.StartupRcon
        $s.Pass = $s.StartupPass
        if ($s.Pid) {
            $process = $procs | Where-Object ProcessId -eq $s.Pid | Select-Object -First 1
            $line = $process.CommandLine
            if ($line -match '(?i)(?:^|\s)-PseudoPlayer\.SpawnCount\s+"?(\d+)') { $s.SpawnBots = [int]$Matches[1] }
            if ($line -match '(?i)(?:^|\s)-RemoteAdminPort\s+"?(\d+)') { $s.RconPort = [int]$Matches[1] }
            if ($line -match '(?i)(?:^|\s)\+admin\.password\s+(?:"([^"]*)"|(\S+))') { $s.Pass = "$($Matches[1])$($Matches[2])" }
            if ($line -match '(?i)(?:^|\s)-serverInstancePath\s+(?:"([^"]+)"|(\S+))') {
                $instance = "$($Matches[1])$($Matches[2])"
                if ([IO.Path]::IsPathRooted($instance)) { $s.MapList = Join-Path $instance 'Admin\MapList.txt' }
            }
            $r = Invoke-Rcon $s @(, @('serverInfo'))
            if ($r -and $r[0][0] -eq 'OK') { $s.State = 'live'; $s.Info = $r[0] } else { $s.State = 'starting' }
        } else { $s.State = 'off' }
        $st = $ui["CardState$n"]; $mp = $ui["CardMap$n"]; $pl = $ui["CardPlayers$n"]
        $ui["CardName$n"].Text = $s.Name
        $picMap = ''
        if ($s.State -eq 'live') { $picMap = $s.Info[5] } else { $rws = Read-Rows $s; if ($rws.Count) { $picMap = $rws[0][0] } }
        $s.PicMap = $picMap
        $ui["CardImg$n"].Source = $(if ($picMap) { Get-Thumb $picMap } else { $null })
        switch ($s.State) {
            'live' {
                $st.Text = 'LIVE'; $st.Foreground = $cWhite
                $mp.Text = "$(Map-Name $s.Info[5])  /  $(Mode-Name $s.Info[4])"
                $pl.Text = "$($s.Info[2])/$($s.Info[3]) PLAYERS   ROUND $([int]$s.Info[6] + 1)/$($s.Info[7])"
                if ($s.Info.Count -gt 10 -and $s.Info[8] -eq '2' -and $s.Info[9] -match '^\d+$' -and $s.Info[10] -match '^\d+$') {
                    $pl.Text += "  /  TEAM SCORES $($s.Info[9]) - $($s.Info[10])"
                }
            }
            'starting' { $st.Text = 'STARTING'; $st.Foreground = $cOrange; $mp.Text = 'loading...'; $pl.Text = '' }
            default {
                $st.Text = 'OFFLINE'; $st.Foreground = $cDim
                $rows = Read-Rows $s
                $mp.Text = $(if ($rows.Count) { "first: $(Map-Name $rows[0][0])  /  $(Mode-Name $rows[0][1])" } else { 'no maps in the list' })
                $pl.Text = "$(Get-StartBots $n (Get-StartMode $s)) bots$(if ($set["BotsOn$n"] -ne '1') { ' (Thugbot off)' })"
            }
        }
        $ui["Card$n"].BorderBrush = $(if ($n -eq $script:sel) { $cOrange } elseif ($s.State -eq 'live') { $cWhite } else { $cEdge })
        $ui["CardJoin$n"].Visibility = $(if ($s.State -eq 'live') { 'Visible' } else { 'Collapsed' })
    }
    Update-Selected
}

function Update-Selected {
    $s = Cur-Srv; $n = $s.N
    $ui.SelTitle.Text = "SERVER $n"; $ui.SelName.Text = $s.Name
    $ui.SelImg.Source = $(if ($s.PicMap) { Get-Thumb $s.PicMap } else { $null })
    $ui.SelMap.Text = $(if ($s.State -eq 'live' -and $s.Info) { "NOW: $(Map-Name $s.Info[5])  /  $(Mode-Name $s.Info[4])" } elseif ($s.PicMap) { "STARTS ON: $(Map-Name $s.PicMap)" } else { '' })
    $ui.SelPorts.Text = "GAME $($s.GamePort)   RCON $($s.RconPort)   $($s.Login)"
    $ui.RotTitle.Text = "MAP LIST // SERVER $n"
    switch ($s.State) {
        'live' { $ui.SelStatus.Text = "LIVE: $(Map-Name $s.Info[5]), $(Mode-Name $s.Info[4])`n$($s.Info[2]) of $($s.Info[3]) players"; $ui.SelStatus.Foreground = $cWhite }
        'starting' { $ui.SelStatus.Text = 'STARTING (not answering RCON yet)...'; $ui.SelStatus.Foreground = $cOrange }
        default { $ui.SelStatus.Text = 'OFFLINE'; $ui.SelStatus.Foreground = $cDim }
    }
    $startMode = Get-EditMode $s
    $bots = Get-StartBots $n $startMode
    $auto = $set["AutoBots$n"] -eq '1'
    $ui.ChkAutoBots.IsChecked = $auto
    $ui.TxtBots.Text = "$bots"
    $label = if ($auto -and $modeBotDefaults.ContainsKey($startMode)) { (Mode-Name $startMode).ToUpperInvariant() } else { 'BOTS' }
    $ui.BotsCaption.Text = if ($auto -and $s.State -eq 'live') {
        "$label TARGET"
    } else { "$label ON START" }
    $targetBots = if ($set["BotsOn$n"] -eq '1') { $bots } else { 0 }
    $ui.BtnRestart.Content = if (!$auto -and $s.State -eq 'live' -and $targetBots -ne $s.SpawnBots) { 'RESTART WITH BOT COUNT' } else { 'RESTART SERVER' }
    $ui.TxtTix.Text = "$(Get-Tickets $n)"
    $ticketType = Get-TicketType $n
    $ui.ChkTicketUnranked.IsChecked = $ticketType -eq 'UNRANKED'
    $pct = Get-TicketPercent $n
    $ui.TicketScale.Text = "$ticketType  /  $pct% of the mode default"
    if ($ticketType -eq 'RANKED' -and $pct -lt 75) { $ui.TicketScale.Text += '  /  Ranked minimum 75%' }
    $on = $set["BotsOn$n"] -eq '1'
    $ui.BtnBotsOn.Content = $(if ($on) { 'THUGBOT: ON' } else { 'THUGBOT: OFF' })
    $ui.BtnStart.IsEnabled = $s.State -eq 'off'
    $ui.BtnStop.IsEnabled = $s.State -ne 'off'
    $ui.BtnRestart.IsEnabled = $s.State -ne 'off'
    $ui.BtnRound.IsEnabled = $s.State -eq 'live'
    $ui.BtnNext.IsEnabled = $s.State -eq 'live'
    $ui.BtnPlay.Content = if ($s.State -eq 'live') { 'PLAY SELECTED NOW' } else { 'START ON SELECTED' }
}

function Fill-Rotation([int]$keep = -1) {
    $s = Cur-Srv
    $rows = if ($s.State -eq 'starting') { , (Read-Rows $s) } else { , (Read-Rotation $s) }
    $curMap = ''; $curMode = ''
    if ($s.State -eq 'live' -and $s.Info) { $curMap = $s.Info[5]; $curMode = $s.Info[4] }
    $key = "$($s.N)|$curMap|$curMode|$(Get-RotationKey $rows)"
    if ($script:rotationKey -eq $key -and $keep -lt 0) { return }
    if ($keep -lt 0 -and $script:rotationServer -eq $s.N -and
        (Get-RotationKey $script:shownRows) -eq (Get-RotationKey $rows)) {
        $keep = $ui.LstRot.SelectedIndex
    }
    $script:rotationServer = $s.N
    $script:rotationKey = $key
    $script:shownRows = $rows
    $ui.LstRot.Items.Clear()
    for ($i = 0; $i -lt $rows.Count; $i++) {
        $r = $rows[$i]
        $tag = if ($curMap -and $r[0] -ieq $curMap -and $r[1] -ieq $curMode) { '  << NOW' } elseif ($i -eq 0) { '  << FIRST' } else { '' }
        [void]$ui.LstRot.Items.Add((Map-Item $r[0] ('{0,2}  {1,-24} {2}{3}' -f ($i + 1), (Map-Name $r[0]), (Mode-Name $r[1]), $tag)))
    }
    $ui.RotCount.Text = "$($rows.Count) MAPS"
    if ($keep -ge 0 -and $keep -lt $ui.LstRot.Items.Count) { $ui.LstRot.SelectedIndex = $keep }
}

function Select-Server([int]$n) {
    $script:sel = $n; $set.Selected = "$n"; Save-Settings
    Refresh-Servers; Fill-Rotation
}

# the bot start file for server n: made once from BF-Portable's own !StartServerN.bat (its name, ports, password), with the
# engine's pseudo-player options added.
function Get-BotBat($s, [int]$bots) {
    $bat = $s.BotBat
    if (-not (Test-Path $bat)) {
        if (-not (Test-Path $s.Stock)) { throw "Not found: $($s.Stock)" }
        $lines = Get-Content $s.Stock
        if (-not ($lines | Where-Object { $_ -match '^\s*start\s+.*bfh_server_Final\.exe' })) { throw "$($s.Stock) has no 'start bfh_server_Final.exe' line" }
        $out = @("rem Thugbot launcher for server $($s.N): a copy of $(Split-Path $s.Stock -Leaf) plus the engine's pseudo-player bots (Thugbot-Launcher made it).",
            'set BOTS=60',
            'set PSEUDO=-PseudoPlayer.SpawnCount %BOTS% -PseudoPlayer.SetOnlineId true -PseudoPlayer.SuicideRate -1 -PseudoPlayer.ReconnectRate -1 -PseudoPlayer.UpdateInput true -PseudoPlayer.KillRate -1 -PseudoPlayer.DamageRate -1 -PseudoPlayer.ScoreRate -1')
        foreach ($l in $lines) { if ($l -match '^\s*start\s+.*bfh_server_Final\.exe') { $out += "$l %PSEUDO%" } elseif ($l -notmatch '^\s*pause\s*$') { $out += $l } }
        Set-Content $bat $out -Encoding ascii
        Say "Made $(Split-Path $bat -Leaf) from $(Split-Path $s.Stock -Leaf)"
    }
    $text = Get-Content $bat -Raw
    $text = $text -replace '(?m)^set BOTS=\d+', "set BOTS=$bots"
    Set-Content $bat $text -NoNewline -Encoding ascii
    return $bat
}

# runs a program, waits, returns @(exitcode, output) - no console window, stderr kept apart (PowerShell 5 turns
# redirected stderr into errors)
function Run-Exe([string]$exe, [string]$argLine, [string]$dir = $PSScriptRoot) {
    $psi = New-Object Diagnostics.ProcessStartInfo $exe, $argLine
    $psi.WorkingDirectory = $dir; $psi.UseShellExecute = $false; $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
    $p = [Diagnostics.Process]::Start($psi)
    $errTask = $p.StandardError.ReadToEndAsync(); $outTask = $p.StandardOutput.ReadToEndAsync()
    while (-not $p.HasExited) { Pump; Start-Sleep -Milliseconds 100 }
    return , @($p.ExitCode, ($outTask.Result + $errTask.Result))
}

# Thugbot into the server folder - only while no Hardline server runs (all four servers share that folder and its DLLs)
function Install-Bots {
    if (Get-ServerProcs) { Say 'Thugbot already in place (another server is running from the same folder).'; return $true }
    $useOut = Test-Path (Join-Path $PSScriptRoot 'Thugbot-UseOut.txt')
    $vc = 'C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
    $buildBat = Join-Path $PSScriptRoot 'build.bat'
    if (-not $useOut -and (Test-Path $buildBat) -and (Test-Path $vc)) {
        Say 'Building Thugbot (build.bat)...'
        $r = Run-Exe 'cmd.exe' "/c `"`"$buildBat`"`""
        if ($r[0] -ne 0) { Say 'build.bat failed - the server was not started. (Run build.bat by hand to see the errors.)'; return $false }
    }
    Say $(if ($useOut) { 'Installing out\ThugbotCore.dll as it is (Thugbot-UseOut.txt)...' } else { 'Installing Thugbot...' })
    $r = Run-Exe 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $PSScriptRoot 'Install-Thugbot.ps1')`" -Server `"$server`""
    if ($r[0] -ne 0) { Say "Install failed: $(($r[1] -split "`n" | Where-Object { $_.Trim() } | Select-Object -Last 1))"; return $false }
    return $true
}

function Start-Helpers([int]$serverNumber = 1) {
    # chat bridge (!wp / !rec / !save ...) and route hotkeys (F5 - F11), hidden; both quit once the server is gone
    $running = @(Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" -ErrorAction SilentlyContinue | ForEach-Object { $_.CommandLine })
    foreach ($h in @(@('Thugbot-Chat.ps1', @('-Portable', "`"$Portable`"")), @('Thugbot-Keys.ps1', @('-Portable', "`"$Portable`"", '-Player', "`"$($cfg.Name)`"")))) {
        if ($h[0] -eq 'Thugbot-Chat.ps1') {
            $h[1] += @('-ServerNumber', "$serverNumber")
            if ($running | Where-Object { $_ -match 'Thugbot-Chat\.ps1' -and ($_ -match "-ServerNumber\s+$serverNumber\b" -or ($serverNumber -eq 1 -and $_ -notmatch '-ServerNumber')) }) { continue }
        } elseif ($serverNumber -ne 1 -or ($running | Where-Object { $_ -and $_ -match [regex]::Escape($h[0]) })) { continue }
        $p = Join-Path $PSScriptRoot $h[0]
        if (-not (Test-Path $p)) { continue }
        Start-Process powershell -ArgumentList (@('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden', '-File', "`"$p`"") + $h[1]) -WindowStyle Hidden | Out-Null
    }
}

# The game accepts an integer percentage of the mode default. A Ranked instance clamps low values.
function Get-Tickets([int]$n) {
    $t = 0
    if (-not [int]::TryParse([string]$set["Tickets$n"], [ref]$t)) { $t = 1000 }
    [Math]::Max(100, [Math]::Min(5000, $t))
}
function Get-TicketPercent([int]$n) { [int][Math]::Round((Get-Tickets $n) / 10) }
function Get-TicketType([int]$n) {
    if ($set["TicketType$n"]) { return $set["TicketType$n"] }
    $path = Join-Path (Split-Path $srv[$n].MapList) 'startup.txt'
    if (Test-Path -LiteralPath $path) {
        foreach ($line in [IO.File]::ReadAllLines($path)) {
            if ($line -match '^\s*vars\.serverType\s+"?(RANKED|UNRANKED|OFFICIAL|PRIVATE)"?\s*$') { return $Matches[1].ToUpperInvariant() }
        }
    }
    return 'RANKED'
}
function Set-Tickets([int]$n) {
    $pct = Get-TicketPercent $n
    $type = Get-TicketType $n
    $st = Join-Path (Split-Path $srv[$n].MapList) 'startup.txt'
    if (-not (Test-Path -LiteralPath $st)) { throw "Cannot set tickets. Missing $st" }
    $lines = @(Get-Content -LiteralPath $st)
    $preset = @($lines | Where-Object { $_ -match '^\s*vars\.preset\b' } | Select-Object -Last 1)
    $settings = @("vars.serverType $type")
    if ($preset.Count) { $settings += ($preset[0] -replace '(?i)\s+"?true"?\s*$', ' false') }
    $settings += @($lines | Where-Object { $_ -notmatch '^\s*vars\.(serverType|preset|gameModeCounter)\b' })
    $settings += "vars.gameModeCounter $pct"
    # A bot-only restart should not need write access to unchanged tickets.
    if (($lines -join [Environment]::NewLine) -ceq ($settings -join [Environment]::NewLine)) { return }
    $temp = Join-Path (Split-Path $st) ([IO.Path]::GetRandomFileName())
    try {
        [IO.File]::WriteAllLines($temp, [string[]]$settings, [Text.Encoding]::ASCII)
        for ($attempt = 0; ; $attempt++) {
            try { [IO.File]::Replace($temp, $st, [NullString]::Value); break }
            catch [IO.IOException] {
                if ($attempt -ge 5) { throw "Unable to save $st. $($_.Exception.Message)" }
                Start-Sleep -Milliseconds 150
            }
        }
    } finally {
        if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
    }
    Say "Server $n ticket settings saved for next start ($type, $pct%)."
}

function Change-Tickets([int]$delta) {
    $n = $script:sel
    $set["Tickets$n"] = "$([Math]::Max(100, [Math]::Min(5000,(Get-Tickets $n) + $delta)))"
    Set-Tickets $n
    Save-Settings
    Update-Selected
}

function Start-Bf4([int]$n) {
    $s = $srv[$n]
    Refresh-Servers
    if ($s.State -ne 'off') { Say "Server $n is already running."; return }
    if (-not (Start-Backend)) { return }
    $botsOn = $set["BotsOn$n"] -eq '1'
    $bots = Get-StartBots $n (Get-StartMode $s)
    if ($botsOn) { if (-not (Install-Bots)) { return } }
    Set-Tickets $n
    Write-BotProfile $s
    $useBots = $botsOn -and ($bots -gt 0 -or $set["AutoBots$n"] -eq '1')
    if ($useBots) { $bat = Get-BotBat $s $bots } else { $bat = $s.Stock }
    if (-not (Test-Path $bat)) { Say "Not found: $bat"; return }
    $rows = Read-Rows $s
    Say "Starting server $n$(if ($botsOn -and $bots -gt 0) { " with $bots bots" } else { ' (no bots)' })$(if ($rows.Count) { " on $(Map-Name $rows[0][0]), $(Mode-Name $rows[0][1])" })..."
    Start-Process -FilePath $bat -WorkingDirectory $server | Out-Null
    if ($useBots) {
        $node = Get-Command node -ErrorAction SilentlyContinue
        if ($node) {
            $recorder = Join-Path $PSScriptRoot 'tools\Map3D\record.js'
            Start-Process $node.Source -ArgumentList @('"' + $recorder + '" "' + $bat + '"') -WorkingDirectory $server -WindowStyle Hidden | Out-Null
        } else { Say 'Match recording and bot chat require Node.js on the server.' }
    }
    if ($useBots) { Start-Helpers $n }
    Wait-Ms 1500; Refresh-Servers; Fill-Rotation
}

function Stop-Bf4([int]$n) {
    $s = $srv[$n]
    Refresh-Servers
    if ($s.State -eq 'off') { Say "Server $n is not running."; return }
    Say "Stopping server $n..."
    Invoke-Rcon $s @(, @('admin.shutDown')) | Out-Null
    $deadline = (Get-Date).AddSeconds(15)
    while ((Get-Process -Id $s.Pid -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) { Wait-Ms 400 }
    if (Get-Process -Id $s.Pid -ErrorAction SilentlyContinue) { Stop-Process -Id $s.Pid -Force -ErrorAction SilentlyContinue }
    # (2026-10-30: the restart refused because the old process was still there - wait until it has really gone)
    $gone = (Get-Date).AddSeconds(10)
    while ((Get-Process -Id $s.Pid -ErrorAction SilentlyContinue) -and (Get-Date) -lt $gone) { Wait-Ms 300 }
    Say "Server $n stopped."
    Refresh-Servers; Fill-Rotation
}

function Rcon-Do($s, [object[]]$cmds, [string]$what) {
    $r = Invoke-Rcon $s $cmds
    if (-not $r) { Say "Server $($s.N) is not answering."; return $false }
    foreach ($reply in $r) {
        if ($reply[0] -ne 'OK') { Say "$what failed. $($reply -join ' ')"; return $false }
    }
    Say "$what."; return $true
}

# ---------------------------------------------------------------- join
# The web server browser's own link (htdocs\getServerBrowserh.php): bfhlan:// + base64 of the game's start line, with the
# server's game id from the database. The bfhlan handler (BFUlauncher) starts lanbfh.exe with it.
function Get-GameId($s) {
    $mysql = Join-Path $xampp 'mysql\bin\mysql.exe'
    if (Test-Path $mysql) {
        $q = "SELECT gid FROM a_bf_gameservers WHERE mail='$($s.Login)' AND last > UNIX_TIMESTAMP(NOW() - INTERVAL 60 SECOND) ORDER BY gid DESC LIMIT 1"
        $r = Run-Exe $mysql "-h localhost -u api -papi -N -B bf -e `"$q`"" $xampp
        $m = [regex]::Match($r[1], '(?m)^\s*(\d+)\s*$')
        if ($m.Success) { return [int]$m.Groups[1].Value }
    }
    # fallback: the server-list API (as the BF Launcher calls it), matched by server name
    $ini = Join-Path $launcherDir 'Settings.ini'; $key = ''
    if (Test-Path $ini) { foreach ($l in Get-Content $ini) { if ($l -match '^APIKey=(\S+)') { $key = $Matches[1] } } }
    try {
        $list = Invoke-RestMethod -Uri "http://127.0.0.1/api/get_servers_bfh.php?key=$key" -TimeoutSec 4
        foreach ($x in @($list)) { if ($x.gnam -eq $s.Name) { return [int]$x.gid } }
    } catch {}
    return 0
}
# ---------------------------------------------------------------- profile (user + password)
# Logs in through BF-Portable's own login API (htdocs\api\login_api.php, the same one the BF Launcher uses) and joins
# with that account's AuthCode and persona, so a join never picks up another profile's login. The password stays on
# this PC only: it is kept in Thugbot-Launcher.ini encrypted with Windows DPAPI (only this Windows user can read it).
function Protect-Pass([string]$p) { if (-not $p) { return '' }; ConvertFrom-SecureString (ConvertTo-SecureString $p -AsPlainText -Force) }
function Unprotect-Pass([string]$e) {
    if (-not $e) { return '' }
    try { $ss = ConvertTo-SecureString $e; $b = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($ss); try { [Runtime.InteropServices.Marshal]::PtrToStringBSTR($b) } finally { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($b) } } catch { '' }
}
function Invoke-ProfileLogin([string]$u, [string]$p) {
    try { $r = Invoke-RestMethod -Uri 'http://127.0.0.1/api/login_api.php' -Method Post -Body @{ username = $u; password = $p } -TimeoutSec 6 }
    catch { return @('', '', 'the web server did not answer (start the backend first)') }
    if ($r.status -eq 'success' -and $r.AuthCode) { return @(([string]$r.AuthCode).Trim(), [string][int]$r.user_id, '') }
    return @('', '', $(if ($r.message) { $r.message } else { 'login failed' }))
}
function Show-Profile {
    $ui.TxtProfUser.Text = $set.ProfileUser
    $ui.TxtProfState.Text = if ($set.ProfileUser) { "JOIN logs in as $($set.ProfileUser)" + $(if ($set.Persona) { " (persona $($set.Persona))" } else { '' }) } else { 'No profile set: JOIN uses the last web/BF Launcher login.' }
}
function Save-Profile {
    $u = $ui.TxtProfUser.Text.Trim(); $p = $ui.TxtProfPass.Password
    if (-not $u) { $set.ProfileUser = ''; $set.ProfilePass = ''; $set.Persona = ''; Save-Settings; Show-Profile; Say 'Profile cleared.'; return }
    if (-not $p -and $u -eq $set.ProfileUser) { $p = Unprotect-Pass $set.ProfilePass }
    if (-not $p) { Say 'Type the password for that profile.'; return }
    $r = Invoke-ProfileLogin $u $p
    if (-not $r[0]) { Say "Profile login failed for ${u}: $($r[2])"; return }
    $set.ProfileUser = $u; $set.ProfilePass = Protect-Pass $p; $set.Persona = $r[1]; Save-Settings
    $ui.TxtProfPass.Password = ''; Show-Profile; Say "Profile saved: $u (persona $($r[1]))."
}
# BF-Portable's lanbfh needs BF-Portable's dinput8.dll hook in the game folder; other mods replace it.
function Test-ClientHook {
    if (-not $clientDir) { return }
    $want = Join-Path $Portable 'Client-Files\BFH\dinput8.dll'; $have = Join-Path $clientDir 'dinput8.dll'
    if (-not (Test-Path $want)) { return }
    if (-not (Test-Path $have) -or (Get-FileHash $have).Hash -ne (Get-FileHash $want).Hash) {
        Say "Warning: $have is not BF-Portable's hook (another mod replaced it?), so the game may never reach Blaze. Copy $want over it."
    }
}

function Get-Login {
    if ($set.ProfileUser) {
        $r = Invoke-ProfileLogin $set.ProfileUser (Unprotect-Pass $set.ProfilePass)
        if ($r[0]) { if ($set.Persona -ne $r[1]) { $set.Persona = $r[1]; Save-Settings }; return , @($r[0], $r[1]) }
        Say "Profile login failed for $($set.ProfileUser): $($r[2]). Fix it under PROFILE (or clear the user name to use the last web login)."
        return , @('', '', 'quiet')
    }
    # what the last working join used (the game's own log), else the BF Launcher's saved auth code
    $auth = ''; $persona = $set.Persona
    $glog = if ($clientDir) { Join-Path $clientDir 'bf_global.log' } else { '' }
    if ($glog -and (Test-Path $glog)) {
        $t = Get-Content $glog -Raw
        $a = [regex]::Matches($t, '-AuthCode (\S+)'); if ($a.Count) { $auth = $a[$a.Count - 1].Groups[1].Value }
        $p = [regex]::Matches($t, 'personaref=\\?"(\d+)'); if ($p.Count -and -not $persona) { $persona = $p[$p.Count - 1].Groups[1].Value }
    }
    if (-not $auth) { $f = Join-Path $launcherDir 'authcode.txt'; if (Test-Path $f) { $auth = (Get-Content $f -Raw).Trim() } }
    if ($persona -and -not $set.Persona) { $set.Persona = $persona; Save-Settings }
    return , @($auth, $persona)
}
function Join-Bf4([int]$n) {
    $s = $srv[$n]
    if ($s.State -ne 'live') { Say "Server $n is not up yet."; return }
    Say "Finding server $n's game id..."
    $gid = Get-GameId $s
    if (-not $gid) { Say "Server $n is not in the server list yet (give it a few seconds after it loads, then JOIN again)."; return }
    $lg = Get-Login
    if ($lg.Count -gt 2) { return }
    Test-ClientHook
    if (-not $lg[0] -or -not $lg[1]) { Say 'No login found: join once from the web server browser (that saves it), then JOIN works from here.'; return }
    $blaze = '127.0.0.1'
    $line = " -blazeIp $blaze -Render.DebugRendererEnable false -Core.IgnoreAlways true -Core.EnableJuice false -DisplayAsserts false -WaterInteract.Enable 0 -super layout.toc -dataPlatform Win32 -webMode MP -Origin_NoAppFocus -AuthCode $($lg[0]) -requestState State_ClaimReservation -requestStateParams `"<data levelmode=\`"mp\`" personaref=\`"$($lg[1])\`" isspectator=\`"false\`" role=\`"soldier\`" gameid=\`"$gid\`" putinsquad=\`"true\`"></data>`"|$blaze|"
    $url = 'bfhlan://' + [Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes($line))
    Say "Joining $($s.Name) (game $gid)..."
    $handler = Test-Path 'Registry::HKEY_CLASSES_ROOT\bfhlan'
    $ulaunch = if ($clientDir) { Join-Path $clientDir 'BFUlauncher.exe' } else { '' }
    if ($handler) { Start-Process $url }
    elseif ($ulaunch -and (Test-Path $ulaunch)) { Start-Process -FilePath $ulaunch -ArgumentList $url -WorkingDirectory $clientDir }
    else { Say 'The bfhlan:// link handler is not installed (BF-Portable client setup), and BFUlauncher.exe was not found.' }
}

# ---------------------------------------------------------------- vehicles (Thugbot.ini, shared by all servers)
$iniPath = Join-Path $server 'Thugbot.ini'
function Ini-Get([string]$key, [string]$def) {
    if (Test-Path $iniPath) { foreach ($l in Get-Content $iniPath) { if ($l -match "^\s*$key\s*=\s*(.*)$") { return $Matches[1].Trim() } } }
    return $def
}
function Ini-Set([string]$key, [string]$val) {
    $lines = @(if (Test-Path $iniPath) { Get-Content $iniPath } else { '[Thugbot]' })
    $done = $false
    for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match "^\s*$key\s*=") { $lines[$i] = "$key=$val"; $done = $true } }
    if (-not $done) { if ($key -eq 'Vehicles') { $lines += '; Bots get in and drive vehicles (1) or stay on foot (0)' }; $lines += "$key=$val" }
    Set-Content $iniPath $lines -Encoding ascii
}
function Update-Veh {
    $on = (Ini-Get 'Vehicles' '0') -eq '1'; $ui.BtnVeh.Content = $(if ($on) { 'VEHICLES: ON' } else { 'VEHICLES: OFF' })
    $ui.BtnDiff.Content = 'DIFFICULTY: ' + (Ini-Get 'Difficulty' 'hard').ToUpper()
    $ui.BtnAimLearn.Content = $(if ((Ini-Get 'AimLearn' '0') -ne '0') { 'AIM LEARNING: ON' } else { 'AIM LEARNING: OFF' })
    $ui.BtnAimMax.Content = 'LEARN LIMIT: ' + [int]([double](Ini-Get 'AimLearnMaxSkill' '1') * 100) + '%'
    $ui.BtnBanter.Content = if ((Ini-Get 'BotBanter' '1') -eq '0') { 'BOT BANTER: OFF' } else { 'BOT BANTER: ON' }
    $ui.BtnBotChat.Content = if ((Ini-Get 'BotChat' '1') -eq '0') { 'BOT CHAT: OFF' } else { 'BOT CHAT: ON' }
    $ui.BtnVehDmg.Content = 'VEHICLE DMG: ' + [int](Ini-Get 'VehicleDamageToHumans' '100') + '%'
}
# (the ini is read again at once: "ini" in Thugbot_cmd.txt. Applies to running servers, new settings at the next fight.)
function Ini-Apply { try { Set-Content (Join-Path $server 'Thugbot_cmd.txt') 'ini' -Encoding ascii } catch {} }

# ---------------------------------------------------------------- wire up
foreach ($c in $mapCodes) { [void]$ui.LstMaps.Items.Add((Map-Item $c (Map-Name $c) 24)) }
foreach ($m in $modes) { [void]$ui.LstModes.Items.Add($(if ($m[2]) { "$([char]0x2605) $($m[1])" } else { $m[1] })) }
$ui.LstModes.SelectedIndex = 0

foreach ($n in 1..4) { $ui["Card$n"].Add_Click({ $t = [int]$this.Tag; Safe { Select-Server $t } }) }
$ui.BtnBackStart.Add_Click({ Safe { if (Start-Backend) { Say 'Backend running: MySQL, web server, redirector, Hardline emulator.' } } })
$ui.BtnBackStop.Add_Click({ Safe { Stop-Backend } })
$ui.ChkAutoBots.Add_Click({ Safe {
    $n = $script:sel
    $set["AutoBots$n"] = if ($ui.ChkAutoBots.IsChecked) { '1' } else { '0' }
    Write-BotProfile $srv[$n]
    Save-Settings
    Update-Selected
    if ($ui.ChkAutoBots.IsChecked) { Say "Server $n follows each mode's bot count automatically." }
    else { Say "Server $n keeps its current population until restart. Manual count saved." }
} })
$ui.BtnBotsDn.Add_Click({ Safe { Change-Bots -1 } })
$ui.BtnBotsUp.Add_Click({ Safe { Change-Bots 1 } })
$ui.BtnBotsDn.Add_MouseRightButtonUp({ Safe { Change-Bots -63 } })
$ui.BtnBotsUp.Add_MouseRightButtonUp({ Safe { Change-Bots 63 } })
$ui.BtnTixDn.Add_Click({ Safe { Change-Tickets -100 } })
$ui.BtnTixUp.Add_Click({ Safe { Change-Tickets 100 } })
$ui.BtnTixDn.Add_MouseRightButtonUp({ Safe { Change-Tickets -500 } })
$ui.BtnTixUp.Add_MouseRightButtonUp({ Safe { Change-Tickets 500 } })
$ui.ChkTicketUnranked.Add_Click({ Safe {
    $n = $script:sel
    $set["TicketType$n"] = if ($ui.ChkTicketUnranked.IsChecked) { 'UNRANKED' } else { 'RANKED' }
    Set-Tickets $n
    Save-Settings
    Update-Selected
} })
$ui.BtnBotsOn.Add_Click({ Safe { $n = $script:sel; $set["BotsOn$n"] = $(if ($set["BotsOn$n"] -eq '1') { '0' } else { '1' }); Save-Settings; Update-Selected; Say "Server ${n}: Thugbot $(if ($set["BotsOn$n"] -eq '1') { 'on' } else { 'off' }) from its next start." } })
$ui.BtnProfSave.Add_Click({ Safe { Save-Profile } })
$ui.TxtProfPass.Add_KeyDown({ param($s, $e) if ($e.Key -eq 'Return') { Safe { Save-Profile } } })
Show-Profile
$ui.BtnStart.Add_Click({ Safe { Start-Bf4 $script:sel } })
$ui.BtnStop.Add_Click({ Safe { Stop-Bf4 $script:sel } })
$ui.BtnRestart.Add_Click({ Safe { $n = $script:sel; Stop-Bf4 $n; Wait-Ms 2000; Start-Bf4 $n } })
$ui.BtnRound.Add_Click({ Safe { Rcon-Do (Cur-Srv) @(, @('mapList.restartRound')) 'Restarting the round' | Out-Null } })
$ui.BtnNext.Add_Click({ Safe { Rcon-Do (Cur-Srv) @(, @('mapList.runNextRound')) 'Moving to the next map' | Out-Null } })
$ui.BtnVeh.Add_Click({ Safe {
    $v = if ((Ini-Get 'Vehicles' '0') -eq '1') { '0' } else { '1' }
    Ini-Set 'Vehicles' $v
    try { Set-Content (Join-Path $server 'Thugbot_cmd.txt') "vehicles $v" -Encoding ascii } catch {}
    Update-Veh; Say $(if ($v -eq '1') { 'Bots now use vehicles (all servers).' } else { 'Bots stay on foot (all servers).' })
} })
$ui.BtnDiff.Add_Click({ Safe {
    $lv = 'easy', 'normal', 'hard', 'veteran', 'elite'; $k = [array]::IndexOf($lv, (Ini-Get 'Difficulty' 'hard').ToLower())
    $v = $lv[($k + 1) % 5]; Ini-Set 'Difficulty' $v; Ini-Apply; Update-Veh; Say "Bot difficulty: $v (all servers, now)."
} })
$ui.BtnAimLearn.Add_Click({ Safe {
    $v = if ((Ini-Get 'AimLearn' '0') -ne '0') { '0' } else { '1' }
    Ini-Set 'AimLearn' $v; Ini-Apply; Update-Veh; Say $(if ($v -eq '1') { 'Aim learning on (all servers, now).' } else { 'Aim learning off: bots stop changing their aim, what they learned stays in use.' })
} })
$ui.BtnAimMax.Add_Click({ Safe {
    $st = 0, 0.25, 0.5, 0.75, 1; $cur = [double](Ini-Get 'AimLearnMaxSkill' '1'); $next = 0; foreach ($x in $st) { if ($x -gt $cur + 0.01) { $next = $x; break } }
    Ini-Set 'AimLearnMaxSkill' ([string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0}', $next)); Ini-Apply; Update-Veh; Say "Aim learning limit: $([int]($next * 100))% (all servers, now)."
} })
$ui.BtnBanter.Add_Click({ Safe {
    $next = if ((Ini-Get 'BotBanter' '1') -eq '0') { '1' } else { '0' }
    Ini-Set 'BotBanter' $next
    Ini-Apply
    Update-Veh
} })
$ui.BtnBotChat.Add_Click({ Safe {
    $next = if ((Ini-Get 'BotChat' '1') -eq '0') { '1' } else { '0' }
    Ini-Set 'BotChat' $next
    Ini-Apply
    Update-Veh
} })
$ui.BtnVehDmg.Add_Click({ Safe {
    $st = 0, 25, 50, 100, 200, 300, 400; $cur = [int](Ini-Get 'VehicleDamageToHumans' '100'); $next = 0; foreach ($x in $st) { if ($x -gt $cur) { $next = $x; break } }
    Ini-Set 'VehicleDamageToHumans' ([string]$next); Ini-Apply; Update-Veh; Say "Damage from bots' vehicles to people: $next% (all servers, now)."
} })
foreach ($n in 1..4) { $ui["CardJoin$n"].Add_Click({ param($sd, $ev) $ev.Handled = $true; $t = [int]$sd.Tag; Safe { Join-Bf4 $t } }) }   # (the card's own JOIN: the click stays on it, the card isn't selected by it)
$ui.BtnLearned.Add_Click({ Safe { $p = Join-Path $reportDir 'latest.html'; if (Test-Path $p) { Show-Web (New-Object Uri $p).AbsoluteUri 'the learned map (latest)' } else { Say 'No learned map yet - it appears a minute after a round starts.' } } })
$ui.Btn3D.Add_Click({ Safe { Show-3D } })

# ---- updates from GitHub (CHECK FOR UPDATE / UPDATE). The newest release, pre-releases included, against this copy's version
# (VERSION.txt, or the "ThugBot x.y.z" in out\ThugbotCore.dll). Never offers an older version. Updating keeps the user's own files.
$script:updRepo = 'sumemailadress-eng/Battlefield-Hardline-Bots'
$script:updLatest = $null
function Ver-Parse([string]$s) {
    $m = [regex]::Match("$s", '(\d+)\.(\d+)(?:\.(\d+))?')
    if (-not $m.Success) { return $null }
    $c = if ($m.Groups[3].Success) { [int]$m.Groups[3].Value } else { 0 }
    return New-Object Version ([int]$m.Groups[1].Value), ([int]$m.Groups[2].Value), $c
}
function Get-LocalVersion {
    $vf = Join-Path $PSScriptRoot 'VERSION.txt'
    if (Test-Path $vf) { $v = Ver-Parse (Get-Content $vf -TotalCount 1); if ($v) { return $v } }
    $dll = Join-Path $PSScriptRoot 'out\ThugbotCore.dll'
    if (Test-Path $dll) { $m = Select-String -Path $dll -Pattern 'ThugBot (\d+\.\d+(\.\d+)?)' -Encoding ascii | Select-Object -First 1; if ($m) { return Ver-Parse $m.Matches[0].Groups[1].Value } }
    return $null
}
function Get-LatestRelease {
    # newest by publish date, pre-releases too; short timeout so the window doesn't hang
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$($script:updRepo)/releases?per_page=20" -Headers @{ 'User-Agent' = 'Thugbot-Launcher' } -TimeoutSec 8 -ErrorAction Stop
    $r = @($rel | Where-Object { -not $_.draft } | Sort-Object { [datetime]$_.published_at } -Descending) | Select-Object -First 1
    if (-not $r) { return $null }
    $zip = @($r.assets | Where-Object { $_.name -like '*.zip' } | Sort-Object updated_at -Descending) | Select-Object -First 1
    return [pscustomobject]@{ Tag = $r.tag_name; Version = Ver-Parse $r.tag_name; Url = $(if ($zip) { $zip.browser_download_url } else { $r.zipball_url }); Asset = $(if ($zip) { $zip.name } else { 'zipball' }); Page = $r.html_url }
}
function Check-Update([switch]$Quiet) {
    $loc = Get-LocalVersion
    try { $r = Get-LatestRelease } catch {
        $msg = "$($_.Exception.Message)"
        if (-not $Quiet) { Say $(if ($msg -match '403|rate limit') { 'Update check: GitHub says too many requests - try again in an hour.' } else { "Update check failed (offline?): $msg" }) }
        return $null
    }
    $script:updLatest = $r
    if (-not $r -or -not $r.Version) { if (-not $Quiet) { Say 'Update check: no release found on GitHub.' }; return $null }
    if ($loc -and $r.Version -le $loc) { if (-not $Quiet) { Say "Up to date ($loc; newest on GitHub: $($r.Tag))." }; $ui.BtnUpdate.IsEnabled = $false; return $false }
    Say "Update available: $(if ($loc) { $loc } else { 'unknown' }) -> $($r.Version) ($($r.Tag)). Press UPDATE."
    $ui.BtnUpdate.IsEnabled = $true; $ui.BtnUpdate.Content = "UPDATE TO $($r.Tag)"
    return $true
}
# Files of the user's that an update never replaces: settings, paths, logs, shortcuts, backups. Learned data (Data\) and map images only arrive when missing.
function Update-Keep([string]$rel) {
    $n = Split-Path $rel -Leaf
    if ($n -in 'Thugbot.ini', 'Thugbot-Paths.ini', 'Thugbot-Launcher.ini', 'VERSION.txt.user') { return 'keep' }
    if ($n -match '\.(log|lnk)$' -or $n -match '\.bak' -or $rel -match '^(update_backup|lnk_backup|src_backup|backup)') { return 'keep' }
    if ($rel -match '^Data\\Thugbot_doors\\[^\\]+\.doors$') { return 'copy' }
    if ($rel -match '^Data\\' -or $rel -match '^tools\\Map3D\\.*\.(png|jpg|jpeg|webp)$') { return 'missing' }
    return 'copy'
}
function Apply-Update([string]$from, [string]$to, [string]$backup, [switch]$DryRun) {
    $copied = 0; $kept = 0; $added = 0
    foreach ($f in Get-ChildItem $from -Recurse -File) {
        $rel = $f.FullName.Substring($from.Length).TrimStart('\')
        $dst = Join-Path $to $rel; $mode = Update-Keep $rel
        if ($mode -eq 'keep' -and (Test-Path $dst)) { $kept++; continue }
        if ($mode -eq 'missing' -and (Test-Path $dst)) {
            $emptyDowntownSeed = $rel -match '^Data\\Thugbot_learned\\mp_downtown\.(lifts|vroutes)$' -and
                (Get-Item -LiteralPath $dst).Length -eq 0 -and $f.Length -gt 0
            if (-not $emptyDowntownSeed) { $kept++; continue }
        }
        $existed = Test-Path $dst
        if (-not $DryRun) {
            if ($existed) { $b = Join-Path $backup $rel; New-Item -ItemType Directory -Force (Split-Path $b) | Out-Null; Copy-Item $dst $b -Force }
            New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null; Copy-Item $f.FullName $dst -Force
        }
        if ($existed) { $copied++ } else { $added++ }
    }
    return [pscustomobject]@{ Replaced = $copied; Added = $added; Kept = $kept }
}
function Do-Update {
    if (Get-ServerProcs) { Say 'Stop the Hardline servers first, then UPDATE.'; return }
    $r = $script:updLatest; if (-not $r) { if (-not (Check-Update)) { return }; $r = $script:updLatest }
    $loc = Get-LocalVersion
    if ($loc -and $r.Version -le $loc) { Say "Nothing to update: this copy ($loc) is not older than $($r.Tag)."; return }
    $tmp = Join-Path $env:TEMP ("thugbot_update_" + (Get-Date -Format yyyyMMdd_HHmmss)); New-Item -ItemType Directory -Force $tmp | Out-Null
    $zip = Join-Path $tmp 'release.zip'
    Say "Downloading $($r.Tag) ($($r.Asset))..."
    Invoke-WebRequest -Uri $r.Url -OutFile $zip -Headers @{ 'User-Agent' = 'Thugbot-Launcher' } -TimeoutSec 300 -UseBasicParsing -ErrorAction Stop
    Expand-Archive $zip (Join-Path $tmp 'x') -Force
    $root = Join-Path $tmp 'x'; $sub = @(Get-ChildItem $root -Directory); if ($sub.Count -eq 1 -and -not (Get-ChildItem $root -File)) { $root = $sub[0].FullName }
    if (-not (Test-Path (Join-Path $root 'out\ThugbotCore.dll'))) { Say 'The download does not look like a ThugBot release (no out\ThugbotCore.dll) - nothing changed.'; return }
    $backup = Join-Path $PSScriptRoot ("update_backup_" + (Get-Date -Format yyyyMMdd_HHmmss))
    $res = Apply-Update $root $PSScriptRoot $backup
    Set-Content (Join-Path $PSScriptRoot 'VERSION.txt') "$($r.Version)" -Encoding ascii
    Say "Updated to $($r.Tag): $($res.Replaced) files replaced, $($res.Added) added, $($res.Kept) of yours kept. Old files: $backup (Rollback-Update.bat puts them back). Close and reopen the launcher; the next server start installs it."
    if (Test-Path (Join-Path $PSScriptRoot 'build.bat')) { Say 'Note: this copy has build.bat - its own source (src\) is what the next start builds. The update does not change src\.' }
    $ui.BtnUpdate.IsEnabled = $false
}
$ui.BtnCheckUpd.Add_Click({ Safe { Say 'Checking GitHub for a newer release...'; [void](Check-Update) } })
$ui.BtnUpdate.Add_Click({ Safe { Do-Update } })
$ui.BtnGitHub.Add_Click({ Safe { Start-Process 'https://github.com/sumemailadress-eng/Battlefield-Hardline-Bots' } })
$ui.BtnTraining.Add_Click({ Safe {
    $panel=Join-Path $PSScriptRoot 'Thugbot-Training.ps1'
    if(!(Test-Path $panel)){throw 'Training Centre is missing.'}
    Start-Process powershell.exe -WindowStyle Hidden -ArgumentList "-NoProfile -STA -ExecutionPolicy Bypass -File ""$panel""" -WorkingDirectory $PSScriptRoot
} })
$ui.BtnClassic.Add_Click({ Safe { $p = Join-Path $PSScriptRoot 'Thugbot-Control.bat'; if (Test-Path $p) { Start-Process -FilePath $p -WorkingDirectory $PSScriptRoot } } })

# Rotation edits apply to the selected server.
function Get-SelectedRotation($s) {
    $rows = Read-Rotation $s
    if ((Get-RotationKey $rows) -ne (Get-RotationKey $script:shownRows)) {
        Fill-Rotation
        throw 'The rotation changed. Select the entry again.'
    }
    return , $rows
}
function Sel-Mode { $i = $ui.LstModes.SelectedIndex; if ($i -lt 0) { $i = 0 }; $modes[$i] }
function Use-Mode($map, $mode) {
    return $installedMaps.Contains($map) -and $installedMaps[$map] -contains $mode
}
$ui.BtnUp.Add_Click({ Safe {
    $i = $ui.LstRot.SelectedIndex; if ($i -lt 1) { return }
    $s = Cur-Srv; $rows = Get-SelectedRotation $s
    $t = $rows[$i - 1]; $rows[$i - 1] = $rows[$i]; $rows[$i] = $t
    Write-Rows $s $rows; Fill-Rotation ($i - 1)
} })
$ui.BtnDown.Add_Click({ Safe {
    $i = $ui.LstRot.SelectedIndex; if ($i -lt 0) { return }
    $s = Cur-Srv; $rows = Get-SelectedRotation $s
    if ($i -ge $rows.Count - 1) { return }
    $t = $rows[$i + 1]; $rows[$i + 1] = $rows[$i]; $rows[$i] = $t
    Write-Rows $s $rows; Fill-Rotation ($i + 1)
} })
$ui.BtnRemove.Add_Click({ Safe {
    $i = $ui.LstRot.SelectedIndex; if ($i -lt 0) { return }
    $s = Cur-Srv; $rows = Get-SelectedRotation $s
    if ($rows.Count -le 1) { Say 'A server needs at least one map.'; return }
    $new = @(for ($k = 0; $k -lt $rows.Count; $k++) { if ($k -ne $i) { , $rows[$k] } })
    Write-Rows $s $new; Fill-Rotation ([Math]::Min($i, $new.Count - 1)); Refresh-Servers
} })
$ui.BtnRowMode.Add_Click({ Safe {
    $i = $ui.LstRot.SelectedIndex; if ($i -lt 0) { Say 'Select a rotation entry first.'; return }
    $s = Cur-Srv; $rows = Get-SelectedRotation $s
    $code = $rows[$i][0]; $m = Sel-Mode
    if (-not (Use-Mode $code $m[0])) { Say "$(Map-Name $code) does not support $($m[1])."; return }
    $rows[$i][1] = $m[0]
    Write-Rows $s $rows; Fill-Rotation $i
    Say "$(Map-Name $code) will play $($m[1]) the next time that entry loads. Use Play Selected Now to switch immediately."
} })
$ui.BtnPlay.Add_Click({ Safe {
    $s = Cur-Srv; $i = $ui.LstRot.SelectedIndex
    if ($i -lt 0) { Say 'Pick a map in the list first.'; return }
    $rows = Get-SelectedRotation $s
    $r = $rows[$i]
    if ($s.State -eq 'live') {
        if (Rcon-Do $s @(, @('mapList.setNextMapIndex', "$i")) "Queued $(Map-Name $r[0]), $(Mode-Name $r[1])") {
            Rcon-Do $s @(, @('mapList.runNextRound')) "Switching to $(Map-Name $r[0]), $(Mode-Name $r[1])" | Out-Null
        }
        return
    }
    $new = @($rows[$i..($rows.Count - 1)])
    if ($i -gt 0) { $new += $rows[0..($i - 1)] }
    Write-Rows $s $new
    Say "Server $($s.N) will start on $(Map-Name $r[0]), $(Mode-Name $r[1])."
    Refresh-Servers; Fill-Rotation 0
} })
$ui.BtnAdd.Add_Click({ Safe {
    $picked = @($ui.LstMaps.SelectedItems | ForEach-Object { $ui.LstMaps.Items.IndexOf($_) } | Sort-Object)
    if (-not $picked.Count) { Say 'Pick one or more maps on the right (Ctrl or Shift for several).'; return }
    $m = Sel-Mode; $s = Cur-Srv; $rows = Read-Rotation $s; $added = 0
    $unsupported = @()
    foreach ($k in $picked) {
        $code = $mapCodes[$k]
        if (-not (Use-Mode $code $m[0])) { $unsupported += Map-Name $code; continue }
        if ($rows | Where-Object { $_[0] -ieq $code -and $_[1] -ieq $m[0] }) { continue }
        $rows += , @($code, $m[0], '1'); $added++
    }
    if ($added) { Write-Rows $s $rows; Fill-Rotation; Refresh-Servers }
    $result = "Added $added map(s) in $($m[1]) to server $($s.N)."
    if ($unsupported.Count) { $result += " Mode unavailable on $($unsupported -join ', ')." }
    Say $result
} })
$ui.BtnAllMode.Add_Click({ Safe {
    $m = Sel-Mode; $s = Cur-Srv; $rows = Read-Rotation $s
    if (-not $rows.Count) { return }
    $changed = 0
    foreach ($r in $rows) {
        if ((Use-Mode $r[0] $m[0]) -and $r[1] -ne $m[0]) { $r[1] = $m[0]; $changed++ }
    }
    if ($changed) { Write-Rows $s $rows; Fill-Rotation; Refresh-Servers }
    Say "Set $changed supported entries to $($m[1]) on server $($s.N)."
} })
$ui.BtnFill.Add_Click({ Safe {
    $m = Sel-Mode
    $allowed = @($mapCodes | Where-Object { Use-Mode $_ $m[0] })
    if (-not $allowed.Count) { Say "No installed maps support $($m[1])."; return }
    $ok = [Windows.MessageBox]::Show("Replace server $($script:sel)'s map list with $($allowed.Count) maps that support $($m[1])?", 'Thugbot', 'YesNo')
    if ("$ok" -ne 'Yes') { return }
    $rows = @(foreach ($c in $allowed) { , @($c, $m[0], '1') })
    Write-Rows (Cur-Srv) $rows; Fill-Rotation; Refresh-Servers
    Say "Server $($script:sel): $($allowed.Count) maps in $($m[1])."
} })

# ---------------------------------------------------------------- maps page (3D map + learned maps in a WebView2)
$script:wv = $null; $script:webUrl = ''; $script:nodeProc = $null; $script:reportPaths = @()
function Show-Page([string]$page) {
    $maps = $page -eq 'maps'
    $ui.PageServers.Visibility = $(if ($maps) { 'Collapsed' } else { 'Visible' })
    $ui.PageMaps.Visibility = $(if ($maps) { 'Visible' } else { 'Collapsed' })
    $ui.TabServers.Style = $win.FindResource($(if ($maps) { 'Btn' } else { 'OBtn' }))
    $ui.TabMaps.Style = $win.FindResource($(if ($maps) { 'OBtn' } else { 'Btn' }))
    if ($maps) { Fill-Reports }
}
# learned maps: latest.html (the map being played) first, then every map's own page, newest first
function Fill-Reports {
    $ui.LstReports.Items.Clear(); $script:reportPaths = @()
    if (-not (Test-Path $reportDir)) { return }
    $latest = Join-Path $reportDir 'latest.html'
    if (Test-Path $latest) { [void]$ui.LstReports.Items.Add((Map-Item '' 'LATEST (map being played)')); $script:reportPaths += $latest }
    foreach ($f in @(Get-ChildItem $reportDir -Filter *.html -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -ne 'latest.html' } | Sort-Object LastWriteTime -Descending)) {
        $base = $f.BaseName; $i = $base.LastIndexOf('_')
        $code = if ($i -gt 0) { $base.Substring(0, $i) } else { $base }; $mode = if ($i -gt 0) { $base.Substring($i + 1) } else { '' }
        [void]$ui.LstReports.Items.Add((Map-Item $code "$(Map-Name $code)`n$(Mode-Name $mode)  $($f.LastWriteTime.ToString('dd MMM HH:mm'))"))
        $script:reportPaths += $f.FullName
    }
}
# Microsoft's WebView2 .NET files (the Edge engine itself comes with Windows) - downloaded once, Microsoft-signed files only
function Install-WebView2Lib {
    $ver = '1.0.2210.55'
    $url = "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/$ver"
    $tmp = Join-Path $env:TEMP "Microsoft.Web.WebView2.$ver.zip"
    Say "Downloading Microsoft WebView2 $ver from nuget.org..."
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $wc = New-Object Net.WebClient
    $t = $wc.DownloadFileTaskAsync($url, $tmp)
    while (-not $t.IsCompleted) { Pump; Start-Sleep -Milliseconds 100 }
    if ($t.IsFaulted) { Say "Download failed: $($t.Exception.InnerException.Message)"; return $false }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    New-Item -ItemType Directory -Force $libDir | Out-Null
    $zip = [IO.Compression.ZipFile]::OpenRead($tmp)
    try {
        foreach ($name in 'Microsoft.Web.WebView2.Core.dll', 'Microsoft.Web.WebView2.Wpf.dll') {
            $e = @($zip.Entries | Where-Object { $_.FullName -match ('^lib/net4[0-9]*/' + [regex]::Escape($name) + '$') } | Sort-Object FullName)[0]
            if (-not $e) { Say "The WebView2 package has no $name"; return $false }
            [IO.Compression.ZipFileExtensions]::ExtractToFile($e, (Join-Path $libDir $name), $true)
        }
        $e = @($zip.Entries | Where-Object { $_.FullName -eq 'runtimes/win-x64/native/WebView2Loader.dll' })[0]
        if (-not $e) { Say 'The WebView2 package has no 64-bit WebView2Loader.dll'; return $false }
        [IO.Compression.ZipFileExtensions]::ExtractToFile($e, (Join-Path $libDir 'WebView2Loader.dll'), $true)
    } finally { $zip.Dispose(); Remove-Item $tmp -ErrorAction SilentlyContinue }
    foreach ($f in Get-ChildItem $libDir -Filter *.dll) {
        $sig = Get-AuthenticodeSignature $f.FullName
        if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch 'Microsoft') {
            Remove-Item $libDir -Recurse -Force -ErrorAction SilentlyContinue
            Say "$($f.Name) is not signed by Microsoft - removed, maps open in your browser instead."; return $false
        }
    }
    Say 'WebView2 ready.'
    return $true
}
function Ensure-WebView {
    if ($script:wv) { return $true }
    if (-not (Test-Path (Join-Path $libDir 'Microsoft.Web.WebView2.Wpf.dll')) -or -not (Test-Path (Join-Path $libDir 'WebView2Loader.dll'))) {
        $ok = [Windows.MessageBox]::Show("The 3D map and learned maps show inside this window with Microsoft Edge WebView2.`n`nDownload Microsoft's WebView2 package (about 10 MB, from nuget.org) into lib\WebView2 now? (No: they open in your browser.)", 'Maps', 'YesNo')
        if ("$ok" -ne 'Yes') { return $false }
        if (-not (Install-WebView2Lib)) { return $false }
    }
    try {
        if ($env:PATH -notlike "*$libDir*") { $env:PATH = "$libDir;$env:PATH" }   # WebView2Loader.dll is found on the PATH
        Add-Type -Path (Join-Path $libDir 'Microsoft.Web.WebView2.Core.dll')
        Add-Type -Path (Join-Path $libDir 'Microsoft.Web.WebView2.Wpf.dll')
        try { [void][Microsoft.Web.WebView2.Core.CoreWebView2Environment]::GetAvailableBrowserVersionString() }
        catch { Say 'The Microsoft Edge WebView2 Runtime is not installed (get it from https://go.microsoft.com/fwlink/p/?LinkId=2124703) - opening in your browser.'; return $false }
        $w = New-Object Microsoft.Web.WebView2.Wpf.WebView2
        $cp = New-Object Microsoft.Web.WebView2.Wpf.CoreWebView2CreationProperties
        $cp.UserDataFolder = $webData
        $w.CreationProperties = $cp
        [void]$ui.WebHost.Children.Add($w)
        $script:wv = $w
        return $true
    } catch { Say "The built-in map view could not start ($($_.Exception.Message)) - opening in your browser."; return $false }
}
function Show-Web([string]$url, [string]$what) {
    Show-Page 'maps'
    $script:webUrl = $url
    if (Ensure-WebView) { $ui.WebMsg.Visibility = 'Collapsed'; $script:wv.Source = New-Object Uri $url; Say "Showing $what." }
    else { Start-Process $url; Say "Opened $what in your browser." }
}
function Show-3D {
    if (-not (Test-Path (Join-Path $map3dDir 'server.js'))) { Say "3D map not found: $map3dDir"; return }
    if (-not (Port-Open $map3dPort)) {
        $node = Get-Command node -ErrorAction SilentlyContinue
        if (-not $node) { Say 'Node.js is not installed - get it from https://nodejs.org (the 3D map needs it).'; return }
        Say 'Starting the 3D map server...'
        # (hidden; stopped again when the launcher closes)
        $script:nodeProc = Start-Process -FilePath $node.Source -ArgumentList 'server.js' -WorkingDirectory $map3dDir -WindowStyle Hidden -PassThru
        for ($i = 0; $i -lt 30 -and -not (Port-Open $map3dPort); $i++) { Wait-Ms 300 }
        if (-not (Port-Open $map3dPort)) { Say 'The 3D map server did not start (run Open-Thugbot-3DMap.bat to see why).'; return }
    }
    Show-Web "http://localhost:$map3dPort/" 'the 3D map'
}
function Show-Report([int]$i) {
    if ($i -lt 0 -or $i -ge $script:reportPaths.Count) { return }
    Show-Web (New-Object Uri $script:reportPaths[$i]).AbsoluteUri "the learned map ($([IO.Path]::GetFileNameWithoutExtension($script:reportPaths[$i])))"
}
$ui.TabServers.Add_Click({ Safe { Show-Page 'servers' } })
$ui.TabMaps.Add_Click({ Safe { Show-Page 'maps' } })
$ui.BtnShow3D.Add_Click({ Safe { Show-3D } })
$ui.LstReports.Add_SelectionChanged({ Safe { Show-Report $ui.LstReports.SelectedIndex } })
$ui.BtnMapReload.Add_Click({ Safe { if ($script:wv -and $script:webUrl) { $script:wv.Reload() }; Fill-Reports } })
$ui.BtnMapBrowser.Add_Click({ Safe { if ($script:webUrl) { Start-Process $script:webUrl } else { Say 'Pick a map first.' } } })

# ---------------------------------------------------------------- glitch title
$rand = New-Object Random
$tO = New-Object Windows.Media.TranslateTransform; $tB = New-Object Windows.Media.TranslateTransform; $tW = New-Object Windows.Media.TranslateTransform
$ui.TitleO.RenderTransform = $tO; $ui.TitleB.RenderTransform = $tB; $ui.TitleW.RenderTransform = $tW
$gl = @{ burst = 0; wait = 30; tick = 0 }
$glyphs = @('THUGBOT', 'THU6BOT', 'THUGB0T', 'T|-|UGBOT', 'THUG8OT', 'THUGBO7', 'THUG_OT')
$subs = @('HARDLINE // COPS VS CRIMINALS // LAN BOTS', 'HARDL1NE // COPS VS CRIM1NALS // LAN BOTS', 'HARDLINE // C0PS VS CRIMINALS // L4N BOTS', 'HARDLINE // ##PS VS CRIMINALS // LAN BOTS')
function Band { $y = $rand.Next(0, 70); $h = $rand.Next(6, 22); [Windows.Media.RectangleGeometry]::new([Windows.Rect]::new(0, $y, 440, $h)) }
$glTimer = New-Object Windows.Threading.DispatcherTimer
$glTimer.Interval = [TimeSpan]::FromMilliseconds(55)
$glTimer.Add_Tick({
    $gl.tick++
    if ($gl.burst -gt 0) {
        $gl.burst--
        $tO.X = $rand.Next(-12, 13); $tO.Y = $rand.Next(-3, 4); $tB.X = $rand.Next(-12, 13); $tB.Y = $rand.Next(-3, 4)
        $tW.X = $(if ($rand.Next(3) -eq 0) { $rand.Next(-5, 6) } else { 0 })
        $ui.TitleO.Clip = Band; $ui.TitleB.Clip = Band
        $ui.TitleW.Text = $glyphs[$rand.Next($glyphs.Count)]
        $ui.Slice1.Margin = [Windows.Thickness]::new(0, $rand.Next(0, 76), 0, 0); $ui.Slice1.Opacity = $(if ($rand.Next(2)) { 0.9 } else { 0 })
        $ui.Slice2.Margin = [Windows.Thickness]::new($rand.Next(0, 200), $rand.Next(0, 76), 0, 0); $ui.Slice2.Opacity = $(if ($rand.Next(2)) { 0.9 } else { 0 })
        if ($rand.Next(3) -eq 0) { $ui.Sub.Text = $subs[$rand.Next($subs.Count)] }
    } else {
        # resting: a steady split of the two colours with a slow drift
        $d = [Math]::Sin($gl.tick / 9.0)
        $tO.X = -2 - $d; $tO.Y = 0; $tB.X = 2 + $d; $tB.Y = 0; $tW.X = 0
        $ui.TitleO.Clip = $null; $ui.TitleB.Clip = $null
        $ui.TitleW.Text = 'THUGBOT'; $ui.Slice1.Opacity = 0; $ui.Slice2.Opacity = 0
        $ui.Sub.Text = $subs[0]
        $gl.wait--
        if ($gl.wait -le 0) { $gl.burst = $rand.Next(3, 9); $gl.wait = $rand.Next(25, 90) }
    }
})

# police lights: red flashes three times, then blue three times, with a white pop now and then
$cPolR = Brush '#FF2020'; $cPolB = Brush '#2A5CFF'; $cPolW = Brush '#FFFFFF'
$pol = @{ t = 0 }
$polTimer = New-Object Windows.Threading.DispatcherTimer
$polTimer.Interval = [TimeSpan]::FromMilliseconds(65)
$polTimer.Add_Tick({
    $p = $pol.t % 24; $pol.t++
    $r = ($p -eq 0 -or $p -eq 2 -or $p -eq 4); $b = ($p -eq 12 -or $p -eq 14 -or $p -eq 16)
    $w = ($p -eq 8 -or $p -eq 20) -and ($rand.Next(3) -eq 0)
    $ui.LightR.Opacity = $(if ($r) { 1 } else { 0.15 }); $ui.GlowR.Opacity = $(if ($r) { 1 } else { 0 })
    $ui.LightB.Opacity = $(if ($b) { 1 } else { 0.15 }); $ui.GlowB.Opacity = $(if ($b) { 1 } else { 0 })
    $ui.LightW.Opacity = $(if ($w) { 1 } else { 0.1 })
    $ui.TitleB.Foreground = $(if ($r) { $cPolR } elseif ($b) { $cPolB } else { $cPolW })
})

# status every 3 s
$stTimer = New-Object Windows.Threading.DispatcherTimer
$stTimer.Interval = [TimeSpan]::FromSeconds(3)
$stTimer.Add_Tick({ if ($script:busy) { return }; try { Refresh-Servers; Update-Services; Fill-Rotation } catch {} })

# the console window Thugbot-Launcher.bat opened goes away once this window is up (it stays if the launcher fails, to show why)
Add-Type -Name ConsoleWin -Namespace ThugbotLauncher -MemberDefinition '[DllImport("kernel32.dll")] public static extern IntPtr GetConsoleWindow(); [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);'
$win.Add_Loaded({
    try { [void][ThugbotLauncher.ConsoleWin]::ShowWindow([ThugbotLauncher.ConsoleWin]::GetConsoleWindow(), 0) } catch {}
    Safe { Update-Services; Update-Veh; Select-Server $script:sel; $glTimer.Start(); $polTimer.Start(); $stTimer.Start(); Say 'Ready. START BACKEND, pick a server, START SERVER, then JOIN.' }
})
$win.Add_Closed({ $glTimer.Stop(); $polTimer.Stop(); $stTimer.Stop(); if ($script:nodeProc -and -not $script:nodeProc.HasExited) { try { $script:nodeProc.Kill() } catch {} } })
try {
    $padSources=@('PadMenuInput.cs','LauncherController.cs','LauncherPadDialogs.cs') | ForEach-Object {Join-Path $PSScriptRoot "tools\$_"}
    Add-Type -Path $padSources -ReferencedAssemblies @('System','WindowsBase','PresentationCore','PresentationFramework','System.Xaml') -ErrorAction Stop
    $script:launcherPad=New-Object ThugbotLauncher.LauncherController $win
} catch { Say "Controller navigation unavailable. $($_.Exception.Message)" }
try { [void]$win.ShowDialog() } catch { Write-Host "Thugbot Launcher failed: $($_.Exception.Message)"; exit 1 }
