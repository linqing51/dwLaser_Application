using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Net;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;
using System.Xml;

namespace HmiTwin
{
    public class ControlDef
    {
        public int id;
        public string name;
        public string type;
        public int order;
        public Dictionary<string, string> attrs = new Dictionary<string, string>();
        public string text = "";
        public string asset = "";
        public string assetUp = "";
        public string assetDown = "";
        public string fore = "";
        public string back = "";
        public int value;
        public int min;
        public int max;
        public bool visible = true;
        public bool enabled = true;
        public bool pressed;
        public int font;
        public int style;
    }

    public class PageDef
    {
        public int id;
        public string name;
        public string file;
        public int w;
        public int h;
        public string bg;
        public string bgColor;
        public bool transparent;
        public List<ControlDef> controls = new List<ControlDef>();
    }

    public class HmiModel
    {
        public string project;
        public string hmiRoot;
        public int screenWidth = 1024;
        public int screenHeight = 600;
        public int startupPage;
        public long modelVersion;
        public long builtAtUnix;
        public Dictionary<string, int> fonts = new Dictionary<string, int>();
        public List<PageDef> pages = new List<PageDef>();
        public List<string> warnings = new List<string>();
    }

    public class ControlState
    {
        public int id;
        public string text = "";
        public int value;
        public float floatValue;
        public bool visible = true;
        public bool enabled = true;
        public bool pressed;
        public bool focus;
        public string frame = "";
        public string fore = "";
        public string back = "";
    }

    public class StateDto
    {
        public long version;
        public long modelVersion;
        public int page;
        public int prevPage;
        public bool connected;
        public bool handshake;
        public bool frozen;
        public string port;
        public string error;
        public int frameCount;
        public List<ControlState> controls = new List<ControlState>();
        public List<ControlState> prevControls = new List<ControlState>();
    }

    public static class Program
    {
        static readonly object gate = new object();
        static readonly object txGate = new object();
        static readonly object jsonGate = new object();
        static readonly JavaScriptSerializer json = new JavaScriptSerializer();

        static HmiModel model;
        static Dictionary<int, Dictionary<int, ControlState>> states = new Dictionary<int, Dictionary<int, ControlState>>();
        static int currentPage = 0;
        static int prevPage = -1;
        static int underlayPage = -1;
        static int pendingPageNotify = -1;
        static bool frozen;
        static bool handshake;
        static bool connected;
        static string lastError = "";
        static string portName = "COM1";
        static string timeFocusField = "year";
        static Dictionary<string, string> timeRaw = new Dictionary<string, string>();
        static int baudRate = 115200;
        static SerialPort port;
        static Thread readerThread;
        static bool readerRun;
        static List<byte> rx = new List<byte>();
        static long version = 1;
        static long modelVersion = 0;
        static int frameCount;
        static List<string> frameLog = new List<string>();
        static string hmiRoot;
        static string webRoot;
        static int httpPort = 8777;
        static int dropFrames;
        static int delayMs;
        static long lastReloadAt;

        public static void Main(string[] args)
        {
            string baseDir = AppDomain.CurrentDomain.BaseDirectory;
            hmiRoot = Path.GetFullPath(Path.Combine(baseDir, "..", "vTFT_HMI"));
            webRoot = Path.Combine(baseDir, "web");
            bool autoSerial = true;

            for (int i = 0; i < args.Length; i++)
            {
                string a = args[i];
                if (a == "--hmi" && i + 1 < args.Length) hmiRoot = Path.GetFullPath(args[++i]);
                else if (a == "--port" && i + 1 < args.Length) httpPort = int.Parse(args[++i], CultureInfo.InvariantCulture);
                else if (a == "--serial" && i + 1 < args.Length) portName = args[++i];
                else if (a == "--baud" && i + 1 < args.Length) baudRate = int.Parse(args[++i], CultureInfo.InvariantCulture);
                else if (a == "--no-serial") autoSerial = false;
            }
            if (!string.IsNullOrEmpty(Environment.GetEnvironmentVariable("HMITWIN_PORT")))
                httpPort = int.Parse(Environment.GetEnvironmentVariable("HMITWIN_PORT"), CultureInfo.InvariantCulture);
            if (!string.IsNullOrEmpty(Environment.GetEnvironmentVariable("HMITWIN_HMI")))
                hmiRoot = Path.GetFullPath(Environment.GetEnvironmentVariable("HMITWIN_HMI"));

            Log("HmiTwin starting");
            Log("HMI root: " + hmiRoot);
            if (!Directory.Exists(hmiRoot)) Log("ERROR: HMI root not found");
            ReloadModel();
            StartWatcher();
            StartHttp();
            if (autoSerial) TryOpenSerial(portName);
            Log("Open http://localhost:" + httpPort + "/ in a browser");
            Console.WriteLine("HmiTwin ready: http://localhost:" + httpPort + "/");
            Console.WriteLine("Press Ctrl+C to exit.");
            while (true) Thread.Sleep(1000);
        }

        static void Log(string msg)
        {
            string line = DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss.fff", CultureInfo.InvariantCulture) + " " + msg;
            Console.WriteLine(line);
            try
            {
                Directory.CreateDirectory(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "logs"));
                File.AppendAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "logs", "hmitwin.log"), line + Environment.NewLine, Encoding.UTF8);
            }
            catch { }
        }

        static string Json(object o)
        {
            lock (jsonGate) return json.Serialize(o);
        }

        static int U16(byte[] b, int off)
        {
            return ((b[off] & 0xFF) << 8) | (b[off + 1] & 0xFF);
        }

        static uint U32(byte[] b, int off)
        {
            return ((uint)(b[off] & 0xFF) << 24) | ((uint)(b[off + 1] & 0xFF) << 16) | ((uint)(b[off + 2] & 0xFF) << 8) | (uint)(b[off + 3] & 0xFF);
        }

        static string Hex(byte[] b, int off, int len)
        {
            StringBuilder sb = new StringBuilder();
            int end = Math.Min(b.Length, off + len);
            for (int i = off; i < end; i++)
            {
                if (i > off) sb.Append(' ');
                sb.Append(b[i].ToString("X2", CultureInfo.InvariantCulture));
            }
            return sb.ToString();
        }

        static string AssetUrl(string rel)
        {
            if (string.IsNullOrEmpty(rel)) return "";
            rel = rel.Replace('\\', '/');
            string[] parts = rel.Split('/');
            StringBuilder sb = new StringBuilder("/assets/");
            for (int i = 0; i < parts.Length; i++)
            {
                if (i > 0) sb.Append('/');
                sb.Append(Uri.EscapeDataString(parts[i]));
            }
            return sb.ToString();
        }

        static int ParseInt(string s, int fallback)
        {
            if (string.IsNullOrEmpty(s)) return fallback;
            int v;
            if (int.TryParse(s.Trim(), NumberStyles.Integer, CultureInfo.InvariantCulture, out v)) return v;
            return fallback;
        }

        static bool ParseBool(string s, bool fallback)
        {
            if (string.IsNullOrEmpty(s)) return fallback;
            return s.Trim() != "0";
        }

        static void ReloadModel()
        {
            try
            {
                HmiModel m = new HmiModel();
                m.hmiRoot = hmiRoot;
                m.project = "dwLaser";
                m.builtAtUnix = DateTime.Now.Ticks / TimeSpan.TicksPerSecond;
                string prj = Path.Combine(hmiRoot, "dwLaser.tftprj");
                if (!File.Exists(prj)) throw new Exception("dwLaser.tftprj not found: " + prj);

                XmlDocument pdoc = new XmlDocument();
                pdoc.Load(prj);
                XmlElement root = pdoc.DocumentElement;
                string startup = root.GetAttribute("StartupPage");
                m.screenWidth = 1024;
                m.screenHeight = 600;

                string fontsPath = Path.Combine(hmiRoot, "Font", "fonts.xml");
                if (File.Exists(fontsPath))
                {
                    XmlDocument fdoc = new XmlDocument();
                    fdoc.Load(fontsPath);
                    foreach (XmlNode n in fdoc.SelectNodes("fonts/font"))
                    {
                        XmlElement e = (XmlElement)n;
                        m.fonts[e.GetAttribute("id")] = ParseInt(e.GetAttribute("height"), 18);
                    }
                }

                XmlNodeList pageNodes = root.SelectNodes("Pages/Page");
                int idx = 0;
                foreach (XmlNode pn in pageNodes)
                {
                    string rel = ((XmlElement)pn).GetAttribute("RelativePath");
                    string file = Path.Combine(hmiRoot, rel);
                    if (!File.Exists(file))
                    {
                        m.warnings.Add("missing page: " + rel);
                        idx++;
                        continue;
                    }
                    PageDef page = new PageDef();
                    page.id = idx;
                    page.file = rel;
                    page.name = Path.GetFileNameWithoutExtension(rel);
                    XmlDocument d = new XmlDocument();
                    d.Load(file);
                    XmlElement pe = d.DocumentElement;
                    page.w = ParseInt(pe.GetAttribute("width"), m.screenWidth);
                    page.h = ParseInt(pe.GetAttribute("height"), m.screenHeight);
                    page.bg = AssetUrl(pe.GetAttribute("bk_image"));
                    page.bgColor = pe.GetAttribute("bk_color");
                    page.transparent = ParseBool(pe.GetAttribute("bk_transparent"), false);

                    int order = 0;
                    foreach (XmlNode ni in pe.SelectNodes("item"))
                    {
                        XmlElement e = (XmlElement)ni;
                        ControlDef c = new ControlDef();
                        c.id = ParseInt(e.GetAttribute("id"), -1);
                        c.name = e.GetAttribute("name");
                        c.type = e.GetAttribute("type");
                        c.order = order++;
                        foreach (XmlAttribute at in e.Attributes) c.attrs[at.Name] = at.Value;
                        c.text = e.GetAttribute("text");
                        c.asset = AssetUrl(e.GetAttribute("url"));
                        c.assetUp = AssetUrl(e.GetAttribute("url_up"));
                        c.assetDown = AssetUrl(e.GetAttribute("url_down"));
                        if (c.type == "animation" && string.IsNullOrEmpty(c.asset))
                            c.asset = AssetUrl(e.GetAttribute("frame_list"));
                        c.fore = e.GetAttribute("fore_color");
                        if (string.IsNullOrEmpty(c.fore)) c.fore = e.GetAttribute("font_color_up");
                        c.back = e.GetAttribute("bk_color");
                        if (string.IsNullOrEmpty(c.back)) c.back = e.GetAttribute("bkg_color");
                        c.value = ParseInt(e.GetAttribute("value"), 0);
                        c.min = ParseInt(e.GetAttribute("min_value"), 0);
                        c.max = ParseInt(e.GetAttribute("max_value"), 100);
                        c.visible = ParseBool(e.GetAttribute("visible"), true);
                        if (e.HasAttribute("show_condition") && e.GetAttribute("show_condition") == "1")
                            c.visible = false;
                        c.enabled = true;
                        c.pressed = ParseBool(e.GetAttribute("init_state"), false);
                        c.font = ParseInt(e.GetAttribute("font"), 5);
                        c.style = ParseInt(e.GetAttribute("button_style"), 0);
                        // Style 0 is a momentary key: it cannot stay latched at power-up.
                        // Some pages keep a designer-time selection in init_state; honour it
                        // only for latching styles (1/2/3).
                        if (c.style == 0) c.pressed = false;
                        page.controls.Add(c);
                    }
                    m.pages.Add(page);
                    if (!string.IsNullOrEmpty(startup) && rel == startup) m.startupPage = idx;
                    idx++;
                }
                m.modelVersion = DateTime.UtcNow.Ticks;
                modelVersion = m.modelVersion;
                model = m;
                ResetAllStates();
                Log("Model loaded: " + m.pages.Count + " pages, " + CountControls(m) + " controls");
            }
            catch (Exception ex)
            {
                lastError = "model: " + ex.Message;
                Log("MODEL ERROR: " + ex.ToString());
            }
        }

        static int CountControls(HmiModel m)
        {
            int n = 0;
            foreach (PageDef p in m.pages) n += p.controls.Count;
            return n;
        }

        static ControlState MakeDefault(ControlDef c)
        {
            ControlState s = new ControlState();
            s.id = c.id;
            s.text = c.text;
            s.value = c.value;
            s.floatValue = c.value;
            s.visible = c.visible;
            s.enabled = c.enabled;
            s.pressed = c.pressed;
            s.frame = "";
            s.fore = c.fore;
            s.back = c.back;
            return s;
        }

        static void ResetAllStates()
        {
            lock (gate)
            {
                states = new Dictionary<int, Dictionary<int, ControlState>>();
                if (model == null) return;
                foreach (PageDef p in model.pages)
                {
                    Dictionary<int, ControlState> ps = new Dictionary<int, ControlState>();
                    foreach (ControlDef c in p.controls) ps[c.id] = MakeDefault(c);
                    states[p.id] = ps;
                }
                currentPage = model.startupPage;
                prevPage = -1;
                underlayPage = currentPage;
                version++;
            }
        }

        static void ResetPage(int pageId)
        {
            if (model == null) return;
            PageDef p = FindPage(pageId);
            if (p == null) return;
            Dictionary<int, ControlState> ps = new Dictionary<int, ControlState>();
            foreach (ControlDef c in p.controls) ps[c.id] = MakeDefault(c);
            states[pageId] = ps;
        }

        static PageDef FindPage(int id)
        {
            if (model == null) return null;
            foreach (PageDef p in model.pages) if (p.id == id) return p;
            return null;
        }

        static ControlDef FindControl(int page, int id)
        {
            PageDef p = FindPage(page);
            if (p == null) return null;
            foreach (ControlDef c in p.controls) if (c.id == id) return c;
            return null;
        }

        static ControlState GetState(int page, int id)
        {
            Dictionary<int, ControlState> ps;
            if (!states.TryGetValue(page, out ps)) return null;
            ControlState s;
            if (!ps.TryGetValue(id, out s)) return null;
            return s;
        }

        static void Touch()
        {
            version++;
        }

        static void StartHttp()
        {
            Thread t = new Thread(HttpLoop);
            t.IsBackground = true;
            t.Start();
        }

        static void HttpLoop()
        {
            HttpListener listener = new HttpListener();
            bool ok = false;
            try
            {
                listener.Prefixes.Add("http://localhost:" + httpPort + "/");
                listener.Start();
                ok = true;
            }
            catch (Exception ex)
            {
                lastError = "http: " + ex.Message;
                Log("HTTP ERROR: " + ex.ToString());
            }
            if (!ok) return;
            Log("HTTP listening on http://localhost:" + httpPort + "/");
            while (true)
            {
                try
                {
                    HttpListenerContext ctx = listener.GetContext();
                    ThreadPool.QueueUserWorkItem(HandleHttp, ctx);
                }
                catch (Exception ex)
                {
                    Log("HTTP accept error: " + ex.Message);
                }
            }
        }

        static void HandleHttp(object obj)
        {
            HttpListenerContext ctx = (HttpListenerContext)obj;
            HttpListenerRequest req = ctx.Request;
            HttpListenerResponse res = ctx.Response;
            try
            {
                res.Headers["Access-Control-Allow-Origin"] = "*";
                string path = req.Url.AbsolutePath;
                if (req.HttpMethod == "OPTIONS")
                {
                    res.StatusCode = 204;
                    res.Close();
                    return;
                }
                if (path == "/") { ServeFile(res, Path.Combine(webRoot, "index.html"), "text/html; charset=utf-8"); return; }
                if (path == "/app.js") { ServeFile(res, Path.Combine(webRoot, "app.js"), "application/javascript; charset=utf-8"); return; }
                if (path == "/style.css") { ServeFile(res, Path.Combine(webRoot, "style.css"), "text/css; charset=utf-8"); return; }
                if (path == "/api/model")
                {
                    SendJson(res, 200, Json(model));
                    return;
                }
                if (path == "/api/state")
                {
                    SendJson(res, 200, Json(BuildState()));
                    return;
                }
                if (path == "/api/pages")
                {
                    SendJson(res, 200, Json(PagesDto()));
                    return;
                }
                if (path == "/api/health")
                {
                    SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true }, { "port", portName }, { "connected", connected }, { "page", currentPage }, { "frameCount", frameCount }, { "error", lastError } }));
                    return;
                }
                if (path == "/api/frames")
                {
                    int tail = 100;
                    if (req.QueryString["tail"] != null) tail = ParseInt(req.QueryString["tail"], 100);
                    List<string> list = new List<string>();
                    lock (gate)
                    {
                        int start = Math.Max(0, frameLog.Count - tail);
                        for (int i = start; i < frameLog.Count; i++) list.Add(frameLog[i]);
                    }
                    SendJson(res, 200, Json(list));
                    return;
                }
                if (path == "/api/log")
                {
                    string logPath = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "logs", "hmitwin.log");
                    string txt = File.Exists(logPath) ? File.ReadAllText(logPath, Encoding.UTF8) : "";
                    SendText(res, 200, "text/plain; charset=utf-8", txt);
                    return;
                }
                if (path == "/api/reload")
                {
                    ReloadModel();
                    SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true }, { "modelVersion", modelVersion } }));
                    return;
                }
                if (path == "/api/connect")
                {
                    string p = req.QueryString["port"];
                    if (string.IsNullOrEmpty(p)) p = portName;
                    int b = ParseInt(req.QueryString["baud"], baudRate);
                    bool ok = TryOpenSerial(p, b);
                    SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", ok }, { "port", portName }, { "error", lastError } }));
                    return;
                }
                if (path == "/api/disconnect")
                {
                    CloseSerial();
                    SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true } }));
                    return;
                }
                if (path == "/api/handshake")
                {
                    SendHandshake();
                    SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true } }));
                    return;
                }
                if (path == "/api/click")
                {
                    HandleClickApi(req, res);
                    return;
                }
                if (path == "/api/press")
                {
                    HandleButtonStateApi(req, res, true);
                    return;
                }
                if (path == "/api/release")
                {
                    HandleButtonStateApi(req, res, false);
                    return;
                }
                if (path == "/api/action")
                {
                    HandleActionApi(req, res);
                    return;
                }
                if (path == "/api/inject")
                {
                    HandleInjectApi(req, res);
                    return;
                }
                if (path == "/api/text")
                {
                    HandleTextApi(req, res);
                    return;
                }
                if (path.StartsWith("/assets/"))
                {
                    string rel = Uri.UnescapeDataString(path.Substring("/assets/".Length)).Replace('/', '\\');
                    if (rel.Contains("..")) { SendText(res, 403, "text/plain", "forbidden"); return; }
                    string full = Path.GetFullPath(Path.Combine(hmiRoot, rel));
                    if (!full.StartsWith(Path.GetFullPath(hmiRoot), StringComparison.OrdinalIgnoreCase)) { SendText(res, 403, "text/plain", "forbidden"); return; }
                    ServeFile(res, full, ContentType(full));
                    return;
                }
                SendText(res, 404, "text/plain; charset=utf-8", "not found");
            }
            catch (Exception ex)
            {
                lastError = ex.Message;
                try { SendText(res, 500, "text/plain; charset=utf-8", ex.Message); } catch { }
            }
        }

        static object PagesDto()
        {
            List<object> list = new List<object>();
            if (model == null) return list;
            foreach (PageDef p in model.pages)
            {
                list.Add(new Dictionary<string, object> {
                    { "id", p.id }, { "name", p.name }, { "w", p.w }, { "h", p.h },
                    { "bg", p.bg }, { "controls", p.controls.Count }, { "transparent", p.transparent }
                });
            }
            return list;
        }

        static StateDto BuildState()
        {
            StateDto d = new StateDto();
            lock (gate)
            {
                d.version = version;
                d.modelVersion = modelVersion;
                d.page = currentPage;
                d.prevPage = prevPage;
                d.connected = connected;
                d.handshake = handshake;
                d.frozen = frozen;
                d.port = portName;
                d.error = lastError;
                d.frameCount = frameCount;
                PageDef p = FindPage(currentPage);
                if (p != null)
                {
                    Dictionary<int, ControlState> ps = states[p.id];
                    foreach (ControlDef c in p.controls)
                    {
                        ControlState s = ps[c.id];
                        ControlState copy = CopyState(s);
                        d.controls.Add(copy);
                    }
                }
                if (p != null && p.transparent && prevPage >= 0)
                {
                    PageDef pp = FindPage(prevPage);
                    if (pp != null)
                    {
                        Dictionary<int, ControlState> ps = states[pp.id];
                        foreach (ControlDef c in pp.controls) d.prevControls.Add(CopyState(ps[c.id]));
                    }
                }
            }
            return d;
        }

        static ControlState CopyState(ControlState s)
        {
            ControlState c = new ControlState();
            c.id = s.id;
            c.text = s.text;
            c.value = s.value;
            c.floatValue = s.floatValue;
            c.visible = s.visible;
            c.enabled = s.enabled;
            c.pressed = s.pressed;
            c.focus = s.focus;
            c.frame = s.frame;
            c.fore = s.fore;
            c.back = s.back;
            return c;
        }

        static string ContentType(string path)
        {
            string ext = Path.GetExtension(path).ToLowerInvariant();
            if (ext == ".png") return "image/png";
            if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
            if (ext == ".gif") return "image/gif";
            if (ext == ".bmp") return "image/bmp";
            if (ext == ".ttf") return "font/ttf";
            if (ext == ".html") return "text/html; charset=utf-8";
            if (ext == ".js") return "application/javascript; charset=utf-8";
            if (ext == ".css") return "text/css; charset=utf-8";
            return "application/octet-stream";
        }

        static void ServeFile(HttpListenerResponse res, string path, string contentType)
        {
            if (!File.Exists(path)) { SendText(res, 404, "text/plain; charset=utf-8", "missing: " + Path.GetFileName(path)); return; }
            byte[] data = File.ReadAllBytes(path);
            res.StatusCode = 200;
            res.ContentType = contentType;
            res.ContentLength64 = data.Length;
            res.OutputStream.Write(data, 0, data.Length);
            res.Close();
        }

        static void SendText(HttpListenerResponse res, int code, string type, string text)
        {
            byte[] data = Encoding.UTF8.GetBytes(text ?? "");
            res.StatusCode = code;
            res.ContentType = type;
            res.ContentLength64 = data.Length;
            res.OutputStream.Write(data, 0, data.Length);
            res.Close();
        }

        static void SendJson(HttpListenerResponse res, int code, string text)
        {
            SendText(res, code, "application/json; charset=utf-8", text);
        }

        static string ReadBody(HttpListenerRequest req)
        {
            if (!req.HasEntityBody) return "";
            using (StreamReader r = new StreamReader(req.InputStream, Encoding.UTF8)) return r.ReadToEnd();
        }

        static Dictionary<string, object> ParseBody(string body)
        {
            if (string.IsNullOrEmpty(body)) return new Dictionary<string, object>();
            object o = null;
            try { o = json.DeserializeObject(body); } catch { return new Dictionary<string, object>(); }
            if (o is Dictionary<string, object>) return (Dictionary<string, object>)o;
            return new Dictionary<string, object>();
        }

        static string BodyString(Dictionary<string, object> d, string key, string fallback)
        {
            if (d.ContainsKey(key) && d[key] != null) return Convert.ToString(d[key], CultureInfo.InvariantCulture);
            return fallback;
        }

        static int BodyInt(Dictionary<string, object> d, string key, int fallback)
        {
            if (d.ContainsKey(key) && d[key] != null)
            {
                int v;
                if (int.TryParse(Convert.ToString(d[key], CultureInfo.InvariantCulture), out v)) return v;
            }
            return fallback;
        }

        static void HandleClickApi(HttpListenerRequest req, HttpListenerResponse res)
        {
            Dictionary<string, object> body = ParseBody(ReadBody(req));
            int page = BodyInt(body, "page", ParseInt(req.QueryString["page"], currentPage));
            int ctrl = BodyInt(body, "control", ParseInt(req.QueryString["control"], -1));
            string name = BodyString(body, "name", req.QueryString["name"]);
            if (!string.IsNullOrEmpty(name))
            {
                int p2, c2;
                if (FindByName(name, out p2, out c2)) { page = p2; ctrl = c2; }
                else { SendJson(res, 404, Json(new Dictionary<string, object> { { "ok", false }, { "error", "control not found: " + name } })); return; }
            }
            ControlDef c = FindControl(page, ctrl);
            if (c == null) { SendJson(res, 404, Json(new Dictionary<string, object> { { "ok", false }, { "error", "control not found" } })); return; }
            if (c.type != "button") { SendJson(res, 400, Json(new Dictionary<string, object> { { "ok", false }, { "error", "not a button" } })); return; }
            ClickButton(page, ctrl);
            SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true }, { "page", page }, { "control", ctrl }, { "name", c.name }, { "style", c.style } }));
        }

        static void HandleButtonStateApi(HttpListenerRequest req, HttpListenerResponse res, bool pressed)
        {
            Dictionary<string, object> body = ParseBody(ReadBody(req));
            int page = BodyInt(body, "page", ParseInt(req.QueryString["page"], currentPage));
            int ctrl = BodyInt(body, "control", ParseInt(req.QueryString["control"], -1));
            string name = BodyString(body, "name", req.QueryString["name"]);
            if (!string.IsNullOrEmpty(name))
            {
                int p2, c2;
                if (FindByName(name, out p2, out c2)) { page = p2; ctrl = c2; }
            }
            ControlDef c = FindControl(page, ctrl);
            if (c == null) { SendJson(res, 404, Json(new Dictionary<string, object> { { "ok", false }, { "error", "control not found" } })); return; }
            SetLocalPressed(page, ctrl, pressed);
            SendButton(page, ctrl, pressed ? 1 : 0);
            SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true } }));
        }

        static void HandleActionApi(HttpListenerRequest req, HttpListenerResponse res)
        {
            Dictionary<string, object> body = ParseBody(ReadBody(req));
            string action = BodyString(body, "action", req.QueryString["action"]);
            string name = BodyString(body, "name", req.QueryString["name"]);
            int page = BodyInt(body, "page", currentPage);
            int ctrl = BodyInt(body, "control", -1);
            int result = 0;
            string msg = "";
            if (action == "click" && !string.IsNullOrEmpty(name))
            {
                if (FindByName(name, out page, out ctrl)) { ClickButton(page, ctrl); result = 1; }
                else msg = "not found";
            }
            else if (action == "click")
            {
                if (FindControl(page, ctrl) != null) { ClickButton(page, ctrl); result = 1; }
                else msg = "not found";
            }
            else if (action == "setPage")
            {
                int p = BodyInt(body, "page", -1);
                if (p >= 0) { SwitchPage(p); result = 1; }
                else msg = "bad page";
            }
            else if (action == "reload") { ReloadModel(); result = 1; }
            else if (action == "handshake") { SendHandshake(); result = 1; }
            else if (action == "freeze") { frozen = BodyInt(body, "value", 1) != 0; if (!frozen) FlushPending(); result = 1; }
            else msg = "unknown action";
            SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", result == 1 }, { "error", msg }, { "page", page }, { "control", ctrl } }));
        }

        static void HandleInjectApi(HttpListenerRequest req, HttpListenerResponse res)
        {
            Dictionary<string, object> body = ParseBody(ReadBody(req));
            string type = BodyString(body, "type", req.QueryString["type"]);
            if (type == "drop") dropFrames = BodyInt(body, "count", 1);
            else if (type == "delay") delayMs = BodyInt(body, "ms", 0);
            else if (type == "freeze") { frozen = BodyInt(body, "value", 1) != 0; if (!frozen) FlushPending(); }
            else if (type == "disconnect") CloseSerial();
            else if (type == "reconnect") TryOpenSerial(portName, baudRate);
            else if (type == "frame")
            {
                string hex = BodyString(body, "hex", req.QueryString["hex"]);
                byte[] raw = HexToBytes(hex);
                if (raw == null || raw.Length == 0) { SendJson(res, 400, Json(new Dictionary<string, object> { { "ok", false }, { "error", "bad hex" } })); return; }
                int start = 0, end = raw.Length;
                if (raw.Length >= 2 && raw[0] == 0xEE) start = 1;
                int tail = FindFrameTail(raw, start);
                if (tail >= 0) end = tail;
                if (end <= start) { SendJson(res, 400, Json(new Dictionary<string, object> { { "ok", false }, { "error", "empty frame" } })); return; }
                byte[] payload = new byte[end - start];
                Array.Copy(raw, start, payload, 0, payload.Length);
                AddFrameLog("INJECT", "frame", payload);
                try { HandleBody(payload); }
                catch (Exception ex) { lastError = ex.Message; Log("INJECT error: " + ex); SendJson(res, 500, Json(new Dictionary<string, object> { { "ok", false }, { "error", ex.Message } })); return; }
                SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true }, { "page", currentPage }, { "bytes", payload.Length } }));
                return;
            }
            SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true }, { "dropFrames", dropFrames }, { "delayMs", delayMs }, { "frozen", frozen }, { "connected", connected } }));
        }

        static void HandleTextApi(HttpListenerRequest req, HttpListenerResponse res)
        {
            Dictionary<string, object> body = ParseBody(ReadBody(req));
            int page = BodyInt(body, "page", ParseInt(req.QueryString["page"], currentPage));
            int ctrl = BodyInt(body, "control", ParseInt(req.QueryString["control"], -1));
            string name = BodyString(body, "name", req.QueryString["name"]);
            string text = BodyString(body, "text", req.QueryString["text"]);
            if (text == null) text = "";
            if (!string.IsNullOrEmpty(name))
            {
                int p2, c2;
                if (FindByName(name, out p2, out c2)) { page = p2; ctrl = c2; }
                else { SendJson(res, 404, Json(new Dictionary<string, object> { { "ok", false }, { "error", "control not found: " + name } })); return; }
            }
            ControlDef c = FindControl(page, ctrl);
            if (c == null) { SendJson(res, 404, Json(new Dictionary<string, object> { { "ok", false }, { "error", "control not found" } })); return; }
            if (!(c.type == "text" || c.type == "text_display")) { SendJson(res, 400, Json(new Dictionary<string, object> { { "ok", false }, { "error", "not a text control: " + c.type } })); return; }
            byte[] bytes = Encoding.GetEncoding("gb2312").GetBytes(text);
            List<byte> f = new List<byte>();
            f.AddRange(new byte[] { 0xEE, 0xB1, 0x11, (byte)(page >> 8), (byte)(page & 0xFF), (byte)(ctrl >> 8), (byte)(ctrl & 0xFF), 0x11 });
            f.AddRange(bytes);
            f.Add(0x00);
            f.AddRange(new byte[] { 0xFF, 0xFC, 0xFF, 0xFF });
            lock (gate)
            {
                ControlState s = GetState(page, ctrl);
                if (s != null) s.text = text;
                version++;
            }
            WriteSerial(f.ToArray(), "text " + page + "/" + ctrl + " '" + text + "'");
            SendJson(res, 200, Json(new Dictionary<string, object> { { "ok", true }, { "page", page }, { "control", ctrl }, { "name", c.name }, { "text", text }, { "bytes", f.Count } }));
        }

        static int FindFrameTail(byte[] b, int start)
        {
            if (b == null) return -1;
            for (int i = Math.Max(2, start); i + 3 < b.Length; i++)
                if (b[i] == 0xFF && b[i + 1] == 0xFC && b[i + 2] == 0xFF && b[i + 3] == 0xFF) return i;
            return -1;
        }

        static byte[] HexToBytes(string s)
        {
            if (s == null) return null;
            s = s.Replace("0x", "").Replace("0X", "");
            StringBuilder sb = new StringBuilder();
            foreach (char ch in s)
                if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')) sb.Append(ch);
            if (sb.Length < 2 || (sb.Length % 2) != 0) return null;
            byte[] b = new byte[sb.Length / 2];
            for (int i = 0; i < b.Length; i++)
                b[i] = (byte)Convert.ToInt32(sb.ToString(i * 2, 2), 16);
            return b;
        }

        static bool FindByName(string name, out int page, out int ctrl)
        {
            page = -1; ctrl = -1;
            if (model == null) return false;
            foreach (PageDef p in model.pages)
            {
                foreach (ControlDef c in p.controls)
                {
                    if (c.name == name) { page = p.id; ctrl = c.id; return true; }
                }
            }
            return false;
        }

        static void InitTimePage()
        {
            timeRaw.Clear();
            timeFocusField = "year";
            ControlState s = GetState(6, 13);
            if (s != null) s.pressed = true;
        }

        static string TimeFieldName(int controlId)
        {
            switch (controlId)
            {
                case 20: return "year";
                case 21: return "month";
                case 22: return "day";
                case 23: return "hour";
                case 24: return "minute";
                default: return "";
            }
        }

        static int TimeFieldControlId(string field)
        {
            switch (field)
            {
                case "year": return 20;
                case "month": return 21;
                case "day": return 22;
                case "hour": return 23;
                case "minute": return 24;
                default: return -1;
            }
        }

        static int TimeFieldMax(string field) { return field == "year" ? 4 : 2; }

        static void UpdateTimeDisplay(string field)
        {
            int id = TimeFieldControlId(field);
            if (id < 0) return;
            string raw = timeRaw.ContainsKey(field) ? timeRaw[field] : "";
            string disp = raw.PadLeft(TimeFieldMax(field), '0');
            ControlState s = GetState(6, id);
            if (s != null) { s.text = disp; }
        }

        // Local mirror of the time-input page's latch/keypad behaviour. The firmware still
        // receives every button frame; this keeps the browser usable when no board is attached
        // and lets the AI drive the page through the same visible controls.
        static void ApplyTimeLocal(ControlDef c)
        {
            if (c == null) return;
            const string prefix = "GDDC_PAGE_TIME_INPUT_KEY_";
            if (!c.name.StartsWith(prefix)) return;
            string key = c.name.Substring(prefix.Length);
            lock (gate)
            {
                if (key.StartsWith("SEL_"))
                {
                    string field = key.Substring(4).ToLowerInvariant();
                    if (field == "dya") field = "day";
                    if (TimeFieldControlId(field) < 0) return;
                    timeFocusField = field;
                    PageDef p = FindPage(6);
                    if (p != null)
                        foreach (ControlDef b in p.controls)
                            if (b.type == "button" && b.name.StartsWith(prefix + "SEL_"))
                            {
                                ControlState bs = GetState(6, b.id);
                                if (bs != null) bs.pressed = (b.id == c.id);
                            }
                    version++;
                    return;
                }
                if (key.StartsWith("NUM_") && timeFocusField != "")
                {
                    string d = key.Substring(4);
                    string raw = timeRaw.ContainsKey(timeFocusField) ? timeRaw[timeFocusField] : "";
                    if (raw.Length < TimeFieldMax(timeFocusField)) raw += d;
                    timeRaw[timeFocusField] = raw;
                    UpdateTimeDisplay(timeFocusField);
                    version++;
                    return;
                }
                if (key == "CLEAR" && timeFocusField != "")
                {
                    timeRaw[timeFocusField] = "";
                    UpdateTimeDisplay(timeFocusField);
                    version++;
                    return;
                }
                if (key == "DELETE" && timeFocusField != "")
                {
                    string raw = timeRaw.ContainsKey(timeFocusField) ? timeRaw[timeFocusField] : "";
                    if (raw.Length > 0) raw = raw.Substring(0, raw.Length - 1);
                    timeRaw[timeFocusField] = raw;
                    UpdateTimeDisplay(timeFocusField);
                    version++;
                    return;
                }
            }
        }

        static void ClickButton(int page, int ctrl)
        {
            ControlDef c = FindControl(page, ctrl);
            if (c == null) return;
            if (page == 6) ApplyTimeLocal(c);
            else if (c.name.EndsWith("_KEY_MALE") || c.name.EndsWith("_KEY_FEMALE"))
            {
                string other = c.name.EndsWith("_KEY_MALE") ? c.name.Substring(0, c.name.Length - 4) + "FEMALE" : c.name.Substring(0, c.name.Length - 6) + "MALE";
                int op, oc;
                if (FindByName(other, out op, out oc)) SetLocalPressed(op, oc, false);
            }
            int style = c.style;
            if (style == 0)
            {
                SetLocalPressed(page, ctrl, true);
                SendButton(page, ctrl, 1);
                int delay = ParseInt(c.attrs.ContainsKey("external_data_delay") ? c.attrs["external_data_delay"] : "", 50);
                if (delay < 20) delay = 20;
                if (delay > 300) delay = 300;
                Timer t = null;
                t = new Timer(delegate(object o)
                {
                    try { SendButton(page, ctrl, 0); SetLocalPressed(page, ctrl, false); }
                    finally { if (t != null) t.Dispose(); }
                }, null, delay, Timeout.Infinite);
            }
            else if (style == 1)
            {
                ControlState s = GetState(page, ctrl);
                bool nv = s == null ? true : !s.pressed;
                SetLocalPressed(page, ctrl, nv);
                SendButton(page, ctrl, nv ? 1 : 0);
            }
            else if (style == 2)
            {
                SetLocalPressed(page, ctrl, true);
                SendButton(page, ctrl, 1);
            }
            else
            {
                SetLocalPressed(page, ctrl, false);
                SendButton(page, ctrl, 0);
            }
        }

        static void SetLocalPressed(int page, int ctrl, bool pressed)
        {
            lock (gate)
            {
                ControlState s = GetState(page, ctrl);
                if (s != null) s.pressed = pressed;
                version++;
            }
        }

        static void SendButton(int page, int ctrl, int state)
        {
            byte[] frame = new byte[] { 0xEE, 0xB1, 0x11, (byte)(page >> 8), (byte)(page & 0xFF), (byte)(ctrl >> 8), (byte)(ctrl & 0xFF), 0x10, 0x01, (byte)state, 0xFF, 0xFC, 0xFF, 0xFF };
            WriteSerial(frame, "button " + page + "/" + ctrl + " " + state);
        }

        static void SwitchPage(int page)
        {
            PageDef p = FindPage(page);
            if (p == null) { Log("SetScreen unknown page " + page); return; }
            lock (gate)
            {
                if (!p.transparent) underlayPage = page;
                else if (underlayPage < 0) underlayPage = currentPage;
                prevPage = p.transparent ? underlayPage : currentPage;
                currentPage = page;
                ResetPage(page);
                if (page == 6) InitTimePage();
                pendingPageNotify = page;
                version++;
            }
            Log("SetScreen " + page + " " + p.name);
            if (!frozen) FlushPending();
        }

        // If the board was already past its initial SetScreen when the twin attached,
        // the first frame we see may be a control update for page 7 while our model is
        // still on page 0. Follow the page carried by the update so the visual state and
        // subsequent button frames stay in sync with the firmware.
        static void EnsurePage(int page)
        {
            PageDef p = FindPage(page);
            if (p == null) return;
            bool changed = false;
            lock (gate)
            {
                if (currentPage == page) return;
                if (!p.transparent) underlayPage = page;
                else if (underlayPage < 0) underlayPage = currentPage;
                prevPage = p.transparent ? underlayPage : currentPage;
                currentPage = page;
                ResetPage(page);
                if (page == 6) InitTimePage();
                version++;
                changed = true;
            }
            if (changed) Log("Follow page from update " + page + " " + p.name);
        }

        static void FlushPending()
        {
            int p;
            lock (gate) { p = pendingPageNotify; pendingPageNotify = -1; }
            if (p >= 0) SendPageNotify(p);
        }

        static void SendPageNotify(int page)
        {
            WriteSerial(new byte[] { 0xEE, 0xB1, 0x01, (byte)(page >> 8), (byte)(page & 0xFF), 0xFF, 0xFC, 0xFF, 0xFF }, "page notify " + page);
        }

        static void SendHandshake()
        {
            WriteSerial(new byte[] { 0xEE, 0x55 }, "handshake");
            lock (gate) { handshake = true; version++; }
        }

        static bool TryOpenSerial(string name)
        {
            return TryOpenSerial(name, baudRate);
        }

        static bool TryOpenSerial(string name, int baud)
        {
            lock (gate)
            {
                CloseSerialLocked();
                try
                {
                    portName = name;
                    baudRate = baud;
                    port = new SerialPort(name, baud, Parity.None, 8, StopBits.One);
                    port.ReadTimeout = 20;
                    port.WriteTimeout = 100;
                    port.DtrEnable = false;
                    port.RtsEnable = false;
                    port.Open();
                    connected = true;
                    handshake = false;
                    lastError = "";
                    readerRun = true;
                    readerThread = new Thread(SerialReadLoop);
                    readerThread.IsBackground = true;
                    readerThread.Start();
                    version++;
                    Log("Serial opened: " + name + " @" + baud);
                }
                catch (Exception ex)
                {
                    connected = false;
                    port = null;
                    lastError = ex.Message;
                    Log("Serial open failed " + name + ": " + ex.Message);
                    return false;
                }
            }
            SendHandshake();
            return true;
        }

        static void CloseSerial()
        {
            lock (gate) { CloseSerialLocked(); version++; }
        }

        static void CloseSerialLocked()
        {
            readerRun = false;
            try { if (port != null && port.IsOpen) port.Close(); } catch { }
            port = null;
            connected = false;
            handshake = false;
        }

        static void SerialReadLoop()
        {
            byte[] buf = new byte[4096];
            while (true)
            {
                SerialPort sp;
                lock (gate) sp = port;
                if (sp == null || !readerRun) break;
                try
                {
                    int n = sp.BytesToRead;
                    if (n <= 0) { Thread.Sleep(4); continue; }
                    if (n > buf.Length) n = buf.Length;
                    int got = sp.Read(buf, 0, n);
                    if (got > 0) Feed(buf, got);
                }
                catch (TimeoutException) { }
                catch (Exception ex)
                {
                    if (readerRun) Log("Serial read error: " + ex.Message);
                    lock (gate) { connected = false; version++; }
                    break;
                }
            }
        }

        static void WriteSerial(byte[] data, string tag)
        {
            SerialPort sp;
            lock (gate) sp = port;
            if (dropFrames > 0)
            {
                dropFrames--;
                Log("TX DROP " + tag + " " + Hex(data, 0, data.Length));
                return;
            }
            if (delayMs > 0) Thread.Sleep(delayMs);
            lock (txGate)
            {
                try
                {
                    if (sp != null && sp.IsOpen) sp.Write(data, 0, data.Length);
                    else Log("TX (no port) " + tag + " " + Hex(data, 0, data.Length));
                }
                catch (Exception ex)
                {
                    lastError = "tx: " + ex.Message;
                    Log("TX ERROR " + ex.Message + " " + Hex(data, 0, data.Length));
                }
            }
            AddFrameLog("TX", tag, data);
        }

        static void AddFrameLog(string dir, string tag, byte[] data)
        {
            string line = DateTime.Now.ToString("HH:mm:ss.fff", CultureInfo.InvariantCulture) + " " + dir + " " + tag + " | " + Hex(data, 0, data.Length);
            lock (gate)
            {
                frameCount++;
                frameLog.Add(line);
                if (frameLog.Count > 2000) frameLog.RemoveRange(0, frameLog.Count - 2000);
            }
        }

        static void Feed(byte[] data, int len)
        {
            lock (gate)
            {
                for (int i = 0; i < len; i++) rx.Add(data[i]);
            }
            while (true)
            {
                byte[] snapshot;
                lock (gate) snapshot = rx.ToArray();
                int start = -1;
                for (int i = 0; i < snapshot.Length; i++) { if (snapshot[i] == 0xEE) { start = i; break; } }
                if (start < 0) { lock (gate) rx.Clear(); return; }
                if (start > 0) { lock (gate) rx.RemoveRange(0, start); continue; }
                if (snapshot.Length >= 2 && snapshot[1] == 0x55)
                {
                    byte[] hs = new byte[] { 0xEE, 0x55 };
                    lock (gate) rx.RemoveRange(0, 2);
                    AddFrameLog("RX", "handshake", hs);
                    lock (gate) { handshake = true; version++; }
                    Log("Handshake from board");
                    continue;
                }
                int end = -1;
                for (int i = 2; i + 3 < snapshot.Length; i++)
                {
                    if (snapshot[i] == 0xFF && snapshot[i + 1] == 0xFC && snapshot[i + 2] == 0xFF && snapshot[i + 3] == 0xFF) { end = i; break; }
                }
                if (end < 0)
                {
                    if (snapshot.Length > 8192) { lock (gate) rx.Clear(); Log("RX buffer overflow, cleared"); }
                    return;
                }
                byte[] body = new byte[end - 1];
                Array.Copy(snapshot, 1, body, 0, end - 1);
                lock (gate) rx.RemoveRange(0, end + 4);
                AddFrameLog("RX", "frame", body);
                try { HandleBody(body); }
                catch (Exception ex) { Log("RX handle error: " + ex.ToString() + " body=" + Hex(body, 0, body.Length)); }
            }
        }

        static void HandleBody(byte[] b)
        {
            if (b.Length == 0) return;
            int op = b[0];
            if (op == 0x04) { SendHandshake(); return; }
            if (op == 0xB1) { HandleB1(b); return; }
            if (op == 0xB3)
            {
                if (b.Length >= 2)
                {
                    bool f = b[1] == 0;
                    lock (gate) { frozen = f; version++; }
                    Log("ScreenUpdateEnable " + b[1] + " => frozen=" + f);
                    if (!f) FlushPending();
                }
                return;
            }
            if (op == 0x82) { SendRtc(); return; }
            if (op == 0x07 && b.Length >= 5 && b[1] == 0x35 && b[2] == 0x5A && b[3] == 0x53 && b[4] == 0xA5)
            {
                Log("HMI reset command");
                lock (gate) { handshake = false; frozen = false; pendingPageNotify = model == null ? -1 : model.startupPage; currentPage = model == null ? 0 : model.startupPage; version++; }
                Timer t = new Timer(delegate(object o) { SendHandshake(); SendPageNotify(currentPage); }, null, 150, Timeout.Infinite);
                return;
            }
            Log("Unhandled frame op=0x" + op.ToString("X2", CultureInfo.InvariantCulture) + " " + Hex(b, 0, b.Length));
        }

        static void HandleB1(byte[] b)
        {
            if (b.Length < 2) return;
            int sub = b[1];
            if (sub != 0x00 && sub != 0x01 && b.Length >= 4) EnsurePage(U16(b, 2));
            if (sub == 0x00 && b.Length >= 4) { SwitchPage(U16(b, 2)); return; }
            if (sub == 0x01) { SendPageNotify(frozen ? (pendingPageNotify >= 0 ? pendingPageNotify : currentPage) : currentPage); return; }
            if (sub == 0x02 && b.Length >= 8)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                bool f = b[6] != 0;
                ControlState s = GetState(page, ctrl);
                if (s != null) { lock (gate) { s.focus = f; version++; } }
                Log("Focus " + page + "/" + ctrl + " " + f);
                return;
            }
            if (sub == 0x03 && b.Length >= 7)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                bool v = b[6] != 0;
                ControlState s = GetState(page, ctrl);
                if (s != null) { lock (gate) { s.visible = v; version++; } }
                Log("Visible " + page + "/" + ctrl + " " + v);
                return;
            }
            if (sub == 0x04 && b.Length >= 7)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                bool v = b[6] != 0;
                ControlState s = GetState(page, ctrl);
                if (s != null) { lock (gate) { s.enabled = v; version++; } }
                Log("Enable " + page + "/" + ctrl + " " + v);
                return;
            }
            if (sub == 0x07 && b.Length >= 12)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                int sign = b[6];
                int fillByte = b[7];
                int fill = fillByte & 0x0F;
                if (b[8] == 0x02)
                {
                    if (b.Length < 14) { Log("Bad float text frame " + Hex(b, 0, b.Length)); return; }
                    // float: b[9] precision/show, b[10..13] IEEE big endian
                    int prec = b[9] & 0x0F;
                    bool showZeros = (b[9] & 0x80) != 0;
                    byte[] fb = new byte[] { b[13], b[12], b[11], b[10] };
                    float fv = BitConverter.ToSingle(fb, 0);
                    string fs = fv.ToString("F" + prec, CultureInfo.InvariantCulture);
                    if (!showZeros) fs = fs.TrimEnd('0').TrimEnd('.');
                    SetText(page, ctrl, fs, (int)fv);
                    Log("FloatText " + page + "/" + ctrl + " = " + fs);
                }
                else
                {
                    uint uv = U32(b, 8);
                    int sv = sign == 0 ? (int)uv : BitConverter.ToInt32(new byte[] { b[11], b[10], b[9], b[8] }, 0);
                    string s;
                    if (sign != 0 && sv < 0) s = "-" + Math.Abs((long)sv).ToString(fill > 0 ? "D" + fill : "D", CultureInfo.InvariantCulture);
                    else s = (sign != 0 ? sv : (long)uv).ToString(fill > 0 ? "D" + fill : "D", CultureInfo.InvariantCulture);
                    SetText(page, ctrl, s, sv);
                    Log("IntText " + page + "/" + ctrl + " = " + s + " fill=" + fill + " sign=" + sign);
                }
                return;
            }
            if (sub == 0x10 && b.Length >= 6)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                ControlDef c = FindControl(page, ctrl);
                if (c == null) { Log("Update unknown control " + page + "/" + ctrl); return; }
                if (c.type == "button")
                {
                    bool v = b.Length > 6 && b[6] != 0;
                    lock (gate) { ControlState s = GetState(page, ctrl); if (s != null) { s.pressed = v; version++; } }
                    Log("Button " + page + "/" + ctrl + "=" + v);
                }
                else if (c.type == "text" || c.type == "text_display")
                {
                    string t = DecodeText(b, 6, b.Length - 6);
                    SetText(page, ctrl, t, 0);
                    Log("Text " + page + "/" + ctrl + "=\"" + t + "\"");
                }
                else if (c.type == "progress" || c.type == "meter" || c.type == "slider")
                {
                    uint v = b.Length >= 10 ? U32(b, 6) : 0;
                    SetValue(page, ctrl, (int)v);
                    Log("Value " + page + "/" + ctrl + "=" + v);
                }
                else if (c.type == "selector")
                {
                    int v = b.Length > 6 ? b[6] : 0;
                    SetValue(page, ctrl, v);
                    Log("Selector " + page + "/" + ctrl + "=" + v);
                }
                else if (c.type == "image")
                {
                    int v = b.Length >= 8 ? U16(b, 6) : 0;
                    SetValue(page, ctrl, v);
                    Log("Image meter " + page + "/" + ctrl + "=" + v);
                }
                else if (c.type == "animation")
                {
                    if (b.Length >= 8) { SetFrame(page, ctrl, U16(b, 6)); }
                }
                else
                {
                    SetText(page, ctrl, DecodeText(b, 6, b.Length - 6), 0);
                }
                return;
            }
            if (sub == 0x11 && b.Length >= 6)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                SendControlValue(page, ctrl);
                return;
            }
            if (sub == 0x12)
            {
                HandleBatch(b);
                return;
            }
            if (sub == 0x13)
            {
                Log("PopupMenu frame ignored " + Hex(b, 0, b.Length));
                return;
            }
            if (sub == 0x18 && b.Length >= 8)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                string col = Rgb565ToCss(U16(b, 6));
                ControlState s = GetState(page, ctrl);
                if (s != null) { lock (gate) { s.back = col; version++; } }
                Log("BackColor " + page + "/" + ctrl + "=" + col);
                return;
            }
            if (sub == 0x19 && b.Length >= 8)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                string col = Rgb565ToCss(U16(b, 6));
                ControlState s = GetState(page, ctrl);
                if (s != null) { lock (gate) { s.fore = col; version++; } }
                Log("ForeColor " + page + "/" + ctrl + "=" + col);
                return;
            }
            if (sub >= 0x20 && sub <= 0x25 && b.Length >= 6)
            {
                int page = U16(b, 2), ctrl = U16(b, 4);
                if (sub == 0x23 && b.Length >= 7) SetFrame(page, ctrl, b[6]);
                else if (sub == 0x24) SetFrame(page, ctrl, -1);
                else if (sub == 0x25) SetFrame(page, ctrl, 1);
                Log("Animation cmd " + sub.ToString("X2", CultureInfo.InvariantCulture) + " " + page + "/" + ctrl);
                return;
            }
            if (sub == 0x40 && b.Length >= 10)
            {
                Log("Timer " + U16(b, 2) + "/" + U16(b, 4) + " timeout=" + U32(b, 6));
                return;
            }
            if (sub >= 0x41 && sub <= 0x44 && b.Length >= 6)
            {
                Log("Timer cmd " + sub.ToString("X2", CultureInfo.InvariantCulture) + " " + U16(b, 2) + "/" + U16(b, 4));
                return;
            }
            Log("Unhandled B1 " + sub.ToString("X2", CultureInfo.InvariantCulture) + " " + Hex(b, 0, b.Length));
        }

        static void HandleBatch(byte[] b)
        {
            if (b.Length < 4) return;
            int page = U16(b, 2);
            int off = 4;
            int applied = 0;
            while (off + 4 <= b.Length)
            {
                int ctrl = U16(b, off);
                int len = U16(b, off + 2);
                off += 4;
                if (len < 0 || off + len > b.Length)
                {
                    Log("Batch truncated at ctrl " + ctrl + " len " + len + " remain " + (b.Length - off));
                    break;
                }
                ControlDef c = FindControl(page, ctrl);
                if (c == null) { Log("Batch unknown control " + page + "/" + ctrl); off += len; continue; }
                if (c.type == "button")
                {
                    bool v = len >= 1 && b[off] != 0;
                    lock (gate) { ControlState s = GetState(page, ctrl); if (s != null) { s.pressed = v; version++; } }
                }
                else if (c.type == "text" || c.type == "text_display")
                {
                    string t = DecodeText(b, off, len);
                    SetText(page, ctrl, t, 0);
                }
                else if (c.type == "progress" || c.type == "meter" || c.type == "slider")
                {
                    uint v = len >= 4 ? U32(b, off) : 0;
                    SetValue(page, ctrl, (int)v);
                }
                else if (c.type == "animation" || c.type == "image")
                {
                    int fid = len >= 2 ? U16(b, off) : (len >= 1 ? b[off] : 0);
                    SetFrame(page, ctrl, fid);
                }
                else if (len >= 1)
                {
                    // heuristic for visible/enable on other control types
                    bool v = b[off] != 0;
                    ControlState s = GetState(page, ctrl);
                    if (s != null)
                    {
                        lock (gate)
                        {
                            if (len == 1) { s.visible = v; }
                            else if (len == 2) { s.enabled = v; len = 1; }
                            version++;
                        }
                    }
                }
                off += len;
                applied++;
            }
            Log("Batch page " + page + " applied " + applied + " entries");
        }

        static string DecodeText(byte[] b, int off, int len)
        {
            if (len <= 0) return "";
            int end = off;
            int max = Math.Min(b.Length, off + len);
            while (end < max && b[end] != 0) end++;
            byte[] raw = new byte[end - off];
            Array.Copy(b, off, raw, 0, raw.Length);
            try { return Encoding.GetEncoding(936).GetString(raw); }
            catch { return Encoding.UTF8.GetString(raw); }
        }

        static void SetText(int page, int ctrl, string text, int value)
        {
            lock (gate)
            {
                ControlState s = GetState(page, ctrl);
                if (s != null) { s.text = text ?? ""; s.value = value; version++; }
                if (page == 6)
                {
                    string field = TimeFieldName(ctrl);
                    if (field != "")
                    {
                        string digits = "";
                        foreach (char ch in (text ?? "")) if (ch >= '0' && ch <= '9' && digits.Length < TimeFieldMax(field)) digits += ch;
                        timeRaw[field] = digits.TrimStart('0');
                        if (timeRaw[field].Length == 0) timeRaw[field] = "";
                    }
                }
            }
        }

        static void SetValue(int page, int ctrl, int value)
        {
            lock (gate)
            {
                ControlState s = GetState(page, ctrl);
                if (s != null) { s.value = value; version++; }
            }
        }

        static void SetFrame(int page, int ctrl, int frame)
        {
            lock (gate)
            {
                ControlState s = GetState(page, ctrl);
                if (s != null) { s.frame = frame.ToString(CultureInfo.InvariantCulture); version++; }
            }
        }

        static string Rgb565ToCss(int c)
        {
            int r = ((c >> 11) & 0x1F) * 255 / 31;
            int g = ((c >> 5) & 0x3F) * 255 / 63;
            int b = (c & 0x1F) * 255 / 31;
            return r + ";" + g + ";" + b;
        }

        static void SendControlValue(int page, int ctrl)
        {
            ControlDef c = FindControl(page, ctrl);
            ControlState s = GetState(page, ctrl);
            if (c == null || s == null) return;
            if (c.type == "button")
            {
                WriteSerial(new byte[] { 0xEE, 0xB1, 0x11, (byte)(page >> 8), (byte)(page & 0xFF), (byte)(ctrl >> 8), (byte)(ctrl & 0xFF), 0x10, 0x01, (byte)(s.pressed ? 1 : 0), 0xFF, 0xFC, 0xFF, 0xFF }, "get button");
            }
            else if (c.type == "text" || c.type == "text_display")
            {
                byte[] raw = Encoding.GetEncoding(936).GetBytes(s.text ?? "");
                byte[] body = new byte[7 + raw.Length];
                body[0] = 0xEE; body[1] = 0xB1; body[2] = 0x11;
                body[3] = (byte)(page >> 8); body[4] = (byte)(page & 0xFF);
                body[5] = (byte)(ctrl >> 8); body[6] = (byte)(ctrl & 0xFF);
                Array.Copy(raw, 0, body, 7, raw.Length);
                byte[] frame = Concat(body, new byte[] { 0xFF, 0xFC, 0xFF, 0xFF });
                WriteSerial(frame, "get text");
            }
            else
            {
                WriteSerial(new byte[] { 0xEE, 0xB1, 0x11, (byte)(page >> 8), (byte)(page & 0xFF), (byte)(ctrl >> 8), (byte)(ctrl & 0xFF), 0x13, (byte)(s.value >> 24), (byte)(s.value >> 16), (byte)(s.value >> 8), (byte)s.value, 0xFF, 0xFC, 0xFF, 0xFF }, "get value");
            }
        }

        static byte[] Concat(byte[] a, byte[] b)
        {
            byte[] r = new byte[a.Length + b.Length];
            Array.Copy(a, 0, r, 0, a.Length);
            Array.Copy(b, 0, r, a.Length, b.Length);
            return r;
        }

        static void SendRtc()
        {
            DateTime now = DateTime.Now;
            int week = (int)now.DayOfWeek;
            byte[] f = new byte[] {
                0xEE, 0xF7,
                Bcd(now.Year % 100), Bcd(now.Month), Bcd(week), Bcd(now.Day),
                Bcd(now.Hour), Bcd(now.Minute), Bcd(now.Second),
                0xFF, 0xFC, 0xFF, 0xFF
            };
            WriteSerial(f, "rtc " + now.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture));
        }

        static byte Bcd(int v) { return (byte)(((v / 10) << 4) | (v % 10)); }

        static void StartWatcher()
        {
            try
            {
                FileSystemWatcher w = new FileSystemWatcher(hmiRoot);
                w.IncludeSubdirectories = true;
                w.NotifyFilter = NotifyFilters.LastWrite | NotifyFilters.FileName | NotifyFilters.Size | NotifyFilters.DirectoryName;
                FileSystemEventHandler h = delegate(object s, FileSystemEventArgs e)
                {
                    string ext = Path.GetExtension(e.FullPath).ToLowerInvariant();
                    if (ext != ".tft" && ext != ".tftprj" && ext != ".png" && ext != ".jpg" && ext != ".ttf" && ext != ".xml") return;
                    long now = DateTime.Now.Ticks;
                    if (now - lastReloadAt < 4000000) return;
                    lock (gate) { if (now - lastReloadAt < 2500000) return; lastReloadAt = now; }
                    ThreadPool.QueueUserWorkItem(delegate(object o)
                    {
                        Thread.Sleep(300);
                        Log("HMI file changed: " + e.FullPath);
                        ReloadModel();
                    });
                };
                w.Changed += h;
                w.Created += h;
                w.Renamed += delegate(object s, RenamedEventArgs e) { h(s, new FileSystemEventArgs(WatcherChangeTypes.Renamed, Path.GetDirectoryName(e.FullPath), Path.GetFileName(e.FullPath))); };
                w.EnableRaisingEvents = true;
            }
            catch (Exception ex) { Log("Watcher error: " + ex.Message); }
        }
    }
}

