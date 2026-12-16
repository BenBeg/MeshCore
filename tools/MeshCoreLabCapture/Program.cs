using System.IO.Ports;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace MeshCoreLabCapture;

internal static class Program
{
    [STAThread]
    private static void Main()
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new CaptureForm());
    }
}

internal sealed class CaptureForm : Form
{
    private readonly ComboBox portBox = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 125 };
    private readonly ComboBox deviceBox = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 160 };
    private readonly ComboBox phaseBox = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 190 };
    private readonly ComboBox scenarioBox = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 250 };
    private readonly TextBox commitBox = new() { Width = 250, PlaceholderText = "Firmware commit / version (optional)" };
    private readonly TextBox notesBox = new() { Width = 420, Height = 55, Multiline = true, ScrollBars = ScrollBars.Vertical };
    private readonly TextBox statusBox = new() { Multiline = true, ReadOnly = true, Dock = DockStyle.Fill, ScrollBars = ScrollBars.Vertical };
    private readonly Button refreshButton = new() { Text = "Refresh ports", AutoSize = true };
    private readonly Button startButton = new() { Text = "Start capture", AutoSize = true };
    private readonly Button stopButton = new() { Text = "Stop + create ZIP", AutoSize = true, Enabled = false };
    private SerialPort? serial;
    private FileStream? rawStream;
    private StreamWriter? timestampWriter;
    private readonly object fileLock = new();
    private string? captureDirectory;
    private DateTimeOffset captureStarted;
    private long bytesCaptured;

    public CaptureForm()
    {
        Text = "MeshCore Lab Capture";
        Width = 760;
        Height = 610;
        MinimumSize = new Size(680, 520);
        StartPosition = FormStartPosition.CenterScreen;

        deviceBox.Items.AddRange(["SenseCAP P1-Pro", "ThinkNode M5 A", "ThinkNode M5 B"]);
        deviceBox.SelectedIndex = 0;
        phaseBox.Items.AddRange(["Vanilla baseline", "Combined fork"]);
        phaseBox.SelectedIndex = 0;
        scenarioBox.Items.AddRange([
            "Cold start and discovery", "Direct messaging", "Repeater forwarding",
            "Room discovery and login", "Room post and synchronization",
            "Concurrent clients", "Peer loss and recovery", "Reboot and persistence",
            "Sustained traffic", "Room history capacity", "Resource / idle diagnostics",
            "Unstructured capture"
        ]);
        scenarioBox.SelectedIndex = 0;

        refreshButton.Click += (_, _) => RefreshPorts();
        startButton.Click += (_, _) => StartCapture();
        stopButton.Click += (_, _) => StopCapture();
        FormClosing += (_, _) => CloseCaptureWithoutExport();

        var grid = new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, Padding = new Padding(12), ColumnCount = 2 };
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        AddRow(grid, "Serial port", Flow(portBox, refreshButton));
        AddRow(grid, "Device", deviceBox);
        AddRow(grid, "Test phase", phaseBox);
        AddRow(grid, "Scenario", scenarioBox);
        AddRow(grid, "Firmware ID", commitBox);
        AddRow(grid, "Notes", notesBox);
        var actions = Flow(startButton, stopButton);
        AddRow(grid, "Capture", actions);
        Controls.Add(statusBox);
        Controls.Add(grid);
        RefreshPorts();
        Log("Ready. Connect one device by USB, select its COM port, then start capture.");
        Log("Raw bytes are preserved separately from the timestamped readable log.");
    }

    private static Control Flow(params Control[] controls)
    {
        var panel = new FlowLayoutPanel { AutoSize = true, WrapContents = true, Dock = DockStyle.Fill };
        panel.Controls.AddRange(controls);
        return panel;
    }

    private static void AddRow(TableLayoutPanel grid, string label, Control control)
    {
        int row = grid.RowCount++;
        grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        grid.Controls.Add(new Label { Text = label, AutoSize = true, Anchor = AnchorStyles.Left, Padding = new Padding(0, 7, 12, 0) }, 0, row);
        control.Margin = new Padding(3, 4, 3, 4);
        grid.Controls.Add(control, 1, row);
    }

    private void RefreshPorts()
    {
        string? selected = portBox.SelectedItem?.ToString();
        portBox.Items.Clear();
        foreach (string port in SerialPort.GetPortNames().OrderBy(p => p, StringComparer.OrdinalIgnoreCase))
            portBox.Items.Add(port);
        if (selected is not null && portBox.Items.Contains(selected)) portBox.SelectedItem = selected;
        else if (portBox.Items.Count > 0) portBox.SelectedIndex = 0;
        Log(portBox.Items.Count == 0 ? "No COM ports detected. Connect a USB data cable and refresh." : $"Detected {portBox.Items.Count} COM port(s).");
    }

    private void StartCapture()
    {
        if (portBox.SelectedItem is null) { MessageBox.Show(this, "Select a COM port first."); return; }
        try
        {
            captureStarted = DateTimeOffset.UtcNow;
            string stamp = captureStarted.ToLocalTime().ToString("yyyyMMdd-HHmmss");
            string slug = Safe(deviceBox.Text) + "_" + Safe(phaseBox.Text) + "_" + Safe(scenarioBox.Text);
            string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "MeshCoreLabCaptures");
            captureDirectory = Path.Combine(root, stamp + "_" + slug);
            Directory.CreateDirectory(captureDirectory);
            rawStream = new FileStream(Path.Combine(captureDirectory, "serial.raw.bin"), FileMode.CreateNew, FileAccess.Write, FileShare.Read);
            timestampWriter = new StreamWriter(new FileStream(Path.Combine(captureDirectory, "serial.timestamped.txt"), FileMode.CreateNew, FileAccess.Write, FileShare.Read), new UTF8Encoding(false)) { AutoFlush = true };

            serial = new SerialPort(portBox.SelectedItem.ToString()!, 115200, Parity.None, 8, StopBits.One)
            {
                Handshake = Handshake.None,
                ReadTimeout = 500,
                DtrEnable = false,
                RtsEnable = false
            };
            serial.DataReceived += OnDataReceived;
            serial.ErrorReceived += (_, e) => SafeUi(() => Log("Serial error: " + e.EventType));
            serial.Open();

            var manifest = new Dictionary<string, object?>
            {
                ["schema_version"] = 1,
                ["device"] = deviceBox.Text,
                ["phase"] = phaseBox.Text,
                ["scenario"] = scenarioBox.Text,
                ["serial_port"] = portBox.SelectedItem.ToString(),
                ["baud"] = 115200,
                ["data_bits"] = 8,
                ["parity"] = "None",
                ["stop_bits"] = 1,
                ["firmware_id"] = commitBox.Text.Trim(),
                ["radio_profile"] = "910.525 MHz / SF7 / 62.5 kHz / CR5 (verify per device; do not assume)",
                ["host"] = Environment.MachineName,
                ["capture_started_utc"] = captureStarted.ToString("O"),
                ["notes"] = notesBox.Text.Trim()
            };
            File.WriteAllText(Path.Combine(captureDirectory, "manifest.json"), JsonSerializer.Serialize(manifest, new JsonSerializerOptions { WriteIndented = true }));
            bytesCaptured = 0;
            startButton.Enabled = false;
            stopButton.Enabled = true;
            refreshButton.Enabled = false;
            Log($"CAPTURING: {deviceBox.Text} / {phaseBox.Text} / {scenarioBox.Text}");
            Log("Save location: " + captureDirectory);
        }
        catch (Exception ex)
        {
            CloseCaptureWithoutExport();
            MessageBox.Show(this, "Could not start serial capture:\n" + ex.Message, "Capture error", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private void OnDataReceived(object? sender, SerialDataReceivedEventArgs e)
    {
        try
        {
            var sp = (SerialPort)sender!;
            int available = sp.BytesToRead;
            if (available <= 0) return;
            byte[] buffer = new byte[available];
            int count = sp.Read(buffer, 0, buffer.Length);
            if (count <= 0) return;
            var chunk = buffer.AsSpan(0, count).ToArray();
            lock (fileLock)
            {
                rawStream?.Write(chunk, 0, chunk.Length);
                timestampWriter?.WriteLine($"[{DateTimeOffset.UtcNow:O}] RX {count} bytes | {Encoding.UTF8.GetString(chunk).Replace("\r", "\\r").Replace("\n", "\\n\n")}");
                bytesCaptured += count;
            }
            SafeUi(() => Text = $"MeshCore Lab Capture — recording ({bytesCaptured:N0} bytes)");
        }
        catch (Exception ex) { SafeUi(() => Log("Capture read error: " + ex.Message)); }
    }

    private void StopCapture()
    {
        if (captureDirectory is null) return;
        try
        {
            if (serial is not null)
            {
                serial.DataReceived -= OnDataReceived;
                if (serial.IsOpen) serial.Close();
                serial.Dispose();
                serial = null;
            }
            lock (fileLock)
            {
                timestampWriter?.Flush();
                timestampWriter?.Dispose();
                timestampWriter = null;
                rawStream?.Flush(true);
                rawStream?.Dispose();
                rawStream = null;
            }

            var manifestPath = Path.Combine(captureDirectory, "manifest.json");
            using (var doc = JsonDocument.Parse(File.ReadAllText(manifestPath)))
            {
                var data = JsonSerializer.Deserialize<Dictionary<string, JsonElement>>(doc.RootElement.GetRawText())!;
                var updated = data.ToDictionary(k => k.Key, v => (object?)v.Value);
                updated["capture_ended_utc"] = DateTimeOffset.UtcNow.ToString("O");
                updated["duration_seconds"] = (DateTimeOffset.UtcNow - captureStarted).TotalSeconds;
                updated["bytes_captured"] = bytesCaptured;
                File.WriteAllText(manifestPath, JsonSerializer.Serialize(updated, new JsonSerializerOptions { WriteIndented = true }));
            }

            var files = Directory.GetFiles(captureDirectory).OrderBy(p => p, StringComparer.Ordinal).ToArray();
            var checksum = new StringBuilder();
            foreach (string file in files)
            {
                using var sha = SHA256.Create();
                checksum.Append(Convert.ToHexString(sha.ComputeHash(File.ReadAllBytes(file))).ToLowerInvariant())
                    .Append("  ").Append(Path.GetFileName(file)).AppendLine();
            }
            File.WriteAllText(Path.Combine(captureDirectory, "checksums.sha256"), checksum.ToString());

            string zipPath = captureDirectory + ".zip";
            if (File.Exists(zipPath)) File.Delete(zipPath);
            ZipFile.CreateFromDirectory(captureDirectory, zipPath, CompressionLevel.Optimal, false);
            Log($"CAPTURE COMPLETE: {bytesCaptured:N0} bytes");
            Log("ZIP created: " + zipPath);
            Log("Upload this ZIP in the MeshCore project chat. Keep the raw ZIP unchanged.");
            captureDirectory = null;
        }
        catch (Exception ex)
        {
            Log("Export error: " + ex.Message + " | Uncompressed capture folder retained.");
        }
        finally
        {
            startButton.Enabled = true;
            stopButton.Enabled = false;
            refreshButton.Enabled = true;
            Text = "MeshCore Lab Capture";
        }
    }

    private void CloseCaptureWithoutExport()
    {
        try
        {
            if (serial is not null)
            {
                serial.DataReceived -= OnDataReceived;
                if (serial.IsOpen) serial.Close();
                serial.Dispose();
                serial = null;
            }
            lock (fileLock)
            {
                timestampWriter?.Dispose(); timestampWriter = null;
                rawStream?.Dispose(); rawStream = null;
            }
        }
        catch { }
    }

    private void SafeUi(Action action)
    {
        if (IsDisposed || !IsHandleCreated) return;
        try { BeginInvoke(action); } catch (InvalidOperationException) { }
    }

    private void Log(string message)
    {
        if (statusBox.IsDisposed) return;
        statusBox.AppendText($"[{DateTime.Now:HH:mm:ss}] {message}{Environment.NewLine}");
    }

    private static string Safe(string value)
    {
        var invalid = Path.GetInvalidFileNameChars();
        return string.Join("_", value.Split(invalid, StringSplitOptions.RemoveEmptyEntries)).Replace(' ', '-');
    }
}
