using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace ShaderImporterBeta_2v
{
    internal static class Program
    {
        [STAThread]
        static void Main()
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new InstallerForm());
        }
    }

    internal static class Brand
    {
        public const string Product = "ShaderImporterBeta_2v";
        public const string Tagline = "ShaderToy for Resolume 6+ (beta)";
        public const string Version = "2.0.2-beta";
        public const string PluginFile = "ShadertoyLoader4.dll";
        public const string PluginDisplay = "ShaderToy v4";

        public static readonly Color Bg = Color.FromArgb(14, 18, 24);
        public static readonly Color Panel = Color.FromArgb(22, 28, 36);
        public static readonly Color Line = Color.FromArgb(40, 52, 64);
        public static readonly Color Text = Color.FromArgb(232, 238, 244);
        public static readonly Color Muted = Color.FromArgb(140, 156, 172);
        public static readonly Color Accent = Color.FromArgb(0, 210, 190);
    }

    internal sealed class InstallTarget
    {
        public string Path;
        public string Label;
        public override string ToString() { return Label + "  —  " + Path; }
    }

    internal static class Payload
    {
        public static byte[] ReadEmbedded(string name)
        {
            var asm = Assembly.GetExecutingAssembly();
            var full = asm.GetManifestResourceNames()
                .FirstOrDefault(n => n.EndsWith(name, StringComparison.OrdinalIgnoreCase));
            if (full == null)
                throw new InvalidOperationException("Missing embedded resource: " + name);
            using (var s = asm.GetManifestResourceStream(full))
            using (var ms = new MemoryStream())
            {
                s.CopyTo(ms);
                return ms.ToArray();
            }
        }

        public static bool HasEmbedded(string name)
        {
            return Assembly.GetExecutingAssembly().GetManifestResourceNames()
                .Any(n => n.EndsWith(name, StringComparison.OrdinalIgnoreCase));
        }
    }

    internal static class ResolumePaths
    {
        // Resolume 6 and up only (Arena / Avenue, versioned or unversioned).
        static readonly string[] KnownProductFolders =
        {
            "Resolume Arena",
            "Resolume Avenue",
            "Resolume Arena 7",
            "Resolume Avenue 7",
            "Resolume Arena 6",
            "Resolume Avenue 6",
            "Resolume Arena6",
            "Resolume Avenue6",
            "Resolume"
        };

        public static List<string> DocsRoots()
        {
            var roots = new List<string>();
            TryAdd(roots, Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments));
            TryAdd(roots, Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Documents"));
            TryAdd(roots, Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "OneDrive", "Documents"));
            TryAdd(roots, Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "OneDrive - Personal", "Documents"));
            try
            {
                var profile = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
                foreach (var dir in Directory.GetDirectories(profile, "OneDrive*"))
                    TryAdd(roots, Path.Combine(dir, "Documents"));
            }
            catch { }
            return roots.Distinct(StringComparer.OrdinalIgnoreCase).ToList();
        }

        static void TryAdd(List<string> list, string path)
        {
            if (!string.IsNullOrWhiteSpace(path) && Directory.Exists(path))
                list.Add(path);
        }

        static bool IsResolume5Name(string name)
        {
            return Regex.IsMatch(name ?? "", @"(Arena|Avenue)?\s*5\s*$", RegexOptions.IgnoreCase)
                || Regex.IsMatch(name ?? "", @"Arena5|Avenue5", RegexOptions.IgnoreCase);
        }

        public static List<InstallTarget> FindTargets()
        {
            var found = new List<InstallTarget>();
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

            void Add(string path, string label)
            {
                if (string.IsNullOrWhiteSpace(path) || !seen.Add(path)) return;
                found.Add(new InstallTarget { Path = path, Label = label });
            }

            foreach (var docs in DocsRoots())
            {
                foreach (var product in KnownProductFolders)
                {
                    var parent = Path.Combine(docs, product);
                    if (!Directory.Exists(parent)) continue;
                    Add(Path.Combine(parent, "Extra Effects"), product);
                }

                try
                {
                    foreach (var dir in Directory.GetDirectories(docs, "Resolume*"))
                    {
                        var name = Path.GetFileName(dir);
                        if (IsResolume5Name(name)) continue; // skip R5
                        if (KnownProductFolders.Any(k => string.Equals(k, name, StringComparison.OrdinalIgnoreCase)))
                            continue;
                        Add(Path.Combine(dir, "Extra Effects"), name);
                    }
                }
                catch { }
            }

            return found.OrderBy(t => t.Label).ToList();
        }

        public static InstallTarget FromBrowse(string picked)
        {
            if (string.IsNullOrWhiteSpace(picked)) return null;
            picked = picked.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
            var leaf = Path.GetFileName(picked);

            if (leaf != null && leaf.StartsWith("Resolume", StringComparison.OrdinalIgnoreCase)
                && !string.Equals(leaf, "Extra Effects", StringComparison.OrdinalIgnoreCase))
            {
                return new InstallTarget
                {
                    Path = Path.Combine(picked, "Extra Effects"),
                    Label = leaf + " (custom)"
                };
            }

            return new InstallTarget { Path = picked, Label = "Custom Extra Effects" };
        }
    }

    internal class InstallerForm : Form
    {
        readonly CheckedListBox _list;
        readonly CheckBox _sampleChk;
        readonly Label _status;
        readonly List<InstallTarget> _targets = new List<InstallTarget>();

        public InstallerForm()
        {
            Text = Brand.Product + "  " + Brand.Version;
            ClientSize = new Size(720, 540);
            StartPosition = FormStartPosition.CenterScreen;
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            MinimizeBox = false;
            BackColor = Brand.Bg;
            ForeColor = Brand.Text;
            Font = new Font("Segoe UI", 9.5f);

            var header = new Panel { Location = new Point(0, 0), Size = new Size(720, 110), BackColor = Brand.Panel };
            header.Paint += (s, e) =>
            {
                using (var pen = new Pen(Brand.Accent, 2))
                    e.Graphics.DrawLine(pen, 0, header.Height - 1, header.Width, header.Height - 1);
            };
            Controls.Add(header);
            header.Controls.Add(new Label
            {
                Text = Brand.Product,
                Font = new Font("Segoe UI Semibold", 20f, FontStyle.Bold),
                ForeColor = Brand.Accent,
                BackColor = Brand.Panel,
                Location = new Point(28, 18),
                AutoSize = true
            });
            header.Controls.Add(new Label
            {
                Text = Brand.Tagline + "  ·  " + Brand.PluginDisplay,
                ForeColor = Brand.Muted,
                BackColor = Brand.Panel,
                Location = new Point(30, 58),
                AutoSize = true
            });
            header.Controls.Add(new Label
            {
                Text = "Requires Resolume Arena / Avenue 6 or newer (64-bit)",
                ForeColor = Brand.Muted,
                BackColor = Brand.Panel,
                Location = new Point(30, 80),
                AutoSize = true
            });

            Controls.Add(new Label
            {
                Text = "Install into Extra Effects",
                Font = new Font("Segoe UI Semibold", 10f, FontStyle.Bold),
                ForeColor = Brand.Text,
                Location = new Point(28, 128),
                AutoSize = true
            });

            _list = new CheckedListBox
            {
                Location = new Point(28, 154),
                Size = new Size(664, 190),
                BackColor = Brand.Panel,
                ForeColor = Brand.Text,
                BorderStyle = BorderStyle.FixedSingle,
                CheckOnClick = true,
                IntegralHeight = false
            };
            Controls.Add(_list);
            foreach (var t in ResolumePaths.FindTargets())
            {
                _targets.Add(t);
                _list.Items.Add(t, true);
            }

            var browse = MakeButton("Browse Extra Effects…", 28, 358, 200);
            browse.Click += (s, e) => BrowseFolder();
            Controls.Add(browse);

            _sampleChk = new CheckBox
            {
                Text = "Install sample shaders → Documents\\ShaderImporter Samples  (needed for Sample dropdown)",
                Checked = true,
                ForeColor = Brand.Muted,
                Location = new Point(28, 400),
                Size = new Size(664, 24),
                FlatStyle = FlatStyle.Flat
            };
            Controls.Add(_sampleChk);

            Controls.Add(new Label
            {
                Text = "After install: restart Resolume → add ShaderToy v4 as a SOURCE → Sample: Apollonian\n"
                     + "If Browse does nothing: Paste path (Shift+Right-click file → Copy as path).",
                ForeColor = Brand.Muted,
                Location = new Point(28, 432),
                Size = new Size(660, 40)
            });

            _status = new Label
            {
                Text = _list.Items.Count > 0
                    ? "Found " + _list.Items.Count + " Resolume 6+ location(s)."
                    : "No folder found — Browse to Documents\\Resolume Arena\\Extra Effects",
                ForeColor = Brand.Muted,
                Location = new Point(28, 478),
                Size = new Size(420, 24)
            };
            Controls.Add(_status);

            var install = MakeButton("Install", 510, 492, 100);
            install.BackColor = Brand.Accent;
            install.ForeColor = Color.FromArgb(10, 16, 20);
            install.Click += (s, e) => DoInstall();
            Controls.Add(install);

            var close = MakeButton("Close", 620, 492, 72);
            close.Click += (s, e) => Close();
            Controls.Add(close);
        }

        Button MakeButton(string text, int x, int y, int w)
        {
            var b = new Button
            {
                Text = text,
                Location = new Point(x, y),
                Size = new Size(w, 32),
                FlatStyle = FlatStyle.Flat,
                BackColor = Brand.Panel,
                ForeColor = Brand.Text,
                Cursor = Cursors.Hand
            };
            b.FlatAppearance.BorderColor = Brand.Line;
            return b;
        }

        void BrowseFolder()
        {
            using (var dlg = new FolderBrowserDialog())
            {
                dlg.Description = "Select Extra Effects (or your Resolume Arena/Avenue Documents folder)";
                dlg.ShowNewFolderButton = true;
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                var t = ResolumePaths.FromBrowse(dlg.SelectedPath);
                if (t == null) return;
                for (int i = 0; i < _targets.Count; i++)
                {
                    if (string.Equals(_targets[i].Path, t.Path, StringComparison.OrdinalIgnoreCase))
                    {
                        _list.SetItemChecked(i, true);
                        return;
                    }
                }
                _targets.Add(t);
                _list.Items.Add(t, true);
                _status.Text = "Added custom folder.";
                _status.ForeColor = Brand.Accent;
            }
        }

        void DoInstall()
        {
            var selected = new List<InstallTarget>();
            for (int i = 0; i < _list.Items.Count; i++)
                if (_list.GetItemChecked(i)) selected.Add(_targets[i]);

            if (selected.Count == 0)
            {
                MessageBox.Show(this,
                    "Select at least one Extra Effects folder, or Browse to it.",
                    Brand.Product, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            try
            {
                var pluginBytes = Payload.ReadEmbedded(Brand.PluginFile);
                var installed = new List<string>();
                foreach (var t in selected)
                {
                    Directory.CreateDirectory(t.Path);
                    var dest = Path.Combine(t.Path, Brand.PluginFile);
                    File.WriteAllBytes(dest, pluginBytes);
                    installed.Add(dest);
                }

                string sampleDir = null;
                if (_sampleChk.Checked)
                {
                    sampleDir = Path.Combine(
                        Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),
                        "ShaderImporter Samples");
                    Directory.CreateDirectory(sampleDir);
                    foreach (var name in new[] { "apollonian.glsl", "kaleido-raymarch.glsl" })
                    {
                        if (!Payload.HasEmbedded(name)) continue;
                        File.WriteAllBytes(Path.Combine(sampleDir, name), Payload.ReadEmbedded(name));
                    }
                }

                var msg = "Installed " + Brand.PluginDisplay + ":\n\n" + string.Join("\n", installed);
                if (sampleDir != null) msg += "\n\nSamples:\n" + sampleDir;
                msg += "\n\n1. Quit Resolume completely\n"
                     + "2. Reopen Resolume 6+\n"
                     + "3. Add source: " + Brand.PluginDisplay + "\n"
                     + "4. Sample → Apollonian  (or Paste path to a .glsl/.txt)\n"
                     + "5. Knobs should rename to shader params";

                MessageBox.Show(this, msg, Brand.Product, MessageBoxButtons.OK, MessageBoxIcon.Information);
                _status.Text = "Done. Restart Resolume.";
                _status.ForeColor = Brand.Accent;
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, Brand.Product + " - install failed",
                    MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }
    }
}
