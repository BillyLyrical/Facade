/* dandy client — renders facade widget trees as HTML via WebSocket */

(function() {
    "use strict";

    var ws = null;
    var widgets = {};
    var app = document.getElementById("app");
    var status = document.getElementById("status");

    /* Lock is per-origin (host:port). Each dandy session gets its own port,
     * so apps never share a lock; within one app, only one tab drives WS. */
    var LOCK_KEY = "dandy_viewer_lock";
    var LOCK_TTL_MS = 15000;
    var is_primary = false;
    var lock_timer = null;

    /* Make stacked tabs obvious: which port/session is this? */
    if (status)
        status.textContent = "connecting : " + (location.port || "80") + "…";

    function lock_held_by_other() {
        try {
            var raw = localStorage.getItem(LOCK_KEY);
            if (!raw) return false;
            var rec = JSON.parse(raw);
            if (!rec || !rec.id) return false;
            if (rec.id === sessionStorage.dandy_tab_id) return false;
            return (Date.now() - (rec.t || 0)) < LOCK_TTL_MS;
        } catch (e) { return false; }
    }

    function acquire_lock() {
        try {
            if (!sessionStorage.dandy_tab_id)
                sessionStorage.dandy_tab_id = String(Math.random());
            localStorage.setItem(LOCK_KEY, JSON.stringify({
                id: sessionStorage.dandy_tab_id,
                t: Date.now()
            }));
            is_primary = true;
            if (lock_timer) clearInterval(lock_timer);
            lock_timer = setInterval(function() {
                try {
                    localStorage.setItem(LOCK_KEY, JSON.stringify({
                        id: sessionStorage.dandy_tab_id,
                        t: Date.now()
                    }));
                } catch (e) {}
            }, 5000);
            return true;
        } catch (e) { return true; /* private mode: no lock */ }
    }

    function release_lock() {
        if (lock_timer) { clearInterval(lock_timer); lock_timer = null; }
        try {
            var raw = localStorage.getItem(LOCK_KEY);
            if (raw && JSON.parse(raw).id === sessionStorage.dandy_tab_id)
                localStorage.removeItem(LOCK_KEY);
        } catch (e) {}
        is_primary = false;
    }

    function show_secondary() {
        status.textContent = "open in another tab (:" +
            (location.port || "80") + ") — close it or this one";
        status.className = "error";
        if (app) app.innerHTML = "";
    }

    window.addEventListener("storage", function(ev) {
        if (ev.key !== LOCK_KEY) return;
        if (is_primary && lock_held_by_other()) {
            /* stolen (rare): drop our WS so only one client drives signals */
            release_lock();
            if (ws) { ws.onclose = null; try { ws.close(); } catch (e) {} ws = null; }
            show_secondary();
        } else if (!is_primary && !lock_held_by_other()) {
            /* primary went away — take over */
            start_viewer();
        }
    });

    window.addEventListener("beforeunload", release_lock);

    function start_viewer() {
        /* First live tab wins. Auto-open is skipped server-side when a
         * viewer is already attached, so a second tab here is intentional
         * (user opened it) — it stays secondary instead of clobbering. */
        if (lock_held_by_other()) { show_secondary(); return; }
        if (!acquire_lock()) { show_secondary(); return; }
        ws_connect();
    }

    function ws_connect() {
        if (!is_primary) return;
        var proto = location.protocol === "https:" ? "wss:" : "ws:";
        ws = new WebSocket(proto + "//" + location.host + "/ws");

        ws.onopen = function() {
            if (!is_primary) { try { ws.close(); } catch (e) {} return; }
            status.textContent = "connected";
            status.className = "connected";
        };

        ws.onclose = function() {
            if (!is_primary) return;
            status.textContent = "disconnected — reconnecting…";
            status.className = "error";
            setTimeout(ws_connect, 2000);
        };

        ws.onerror = function() {
            status.className = "error";
        };

        ws.onmessage = function(ev) {
            if (!is_primary) return;
            var msg;
            try { msg = JSON.parse(ev.data); } catch(e) { return; }
            if (msg.type === "tree") render_tree(msg);
            else if (msg.type === "var") apply_var(msg);
            else if (msg.type === "css") apply_css(msg.value);
        };
    }

    /* ── CSS injection ── */

    function apply_css(css) {
        var existing = document.getElementById("facade-css");
        if (existing) existing.remove();
        var style = document.createElement("style");
        style.id = "facade-css";
        style.textContent = css;
        document.head.appendChild(style);
    }

    /* ── signal helpers ── */

    function send_signal(name, value) {
        if (!ws || ws.readyState !== 1) return;
        var msg = {type: "signal", name: name};
        if (value !== undefined && value !== null) msg.value = String(value);
        ws.send(JSON.stringify(msg));
    }

    function send_var(key, value) {
        if (!ws || ws.readyState !== 1) return;
        ws.send(JSON.stringify({type: "var", key: key, value: value}));
    }

    function signal_name(props) {
        return props.onclick || props.onchange || props.signal;
    }

    /* ── simple markdown renderer ── */

    function simple_markdown(text) {
        var html = text
            .replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
            .replace(/^### (.+)$/gm, "<h3>$1</h3>")
            .replace(/^## (.+)$/gm, "<h2>$1</h2>")
            .replace(/^# (.+)$/gm, "<h1>$1</h1>")
            .replace(/\*\*(.+?)\*\*/g, "<strong>$1</strong>")
            .replace(/\*(.+?)\*/g, "<em>$1</em>")
            .replace(/`(.+?)`/g, "<code>$1</code>")
            .replace(/\[(.+?)\]\((.+?)\)/g, function(_m, label, url) {
                /* url is entity-escaped from the pass above - decode the
                 * &amp; form before the scheme check so multi-param URLs
                 * still resolve. Must not splice url raw into the attribute:
                 * that is the real href hole (javascript: scheme, or a
                 * quote breakout). Re-escape for attribute context. */
                var href = safe_href(url.replace(/&amp;/g, "&"))
                    .replace(/&/g, "&amp;").replace(/"/g, "&quot;");
                return '<a href="' + href + '" target="_blank" rel="noopener noreferrer">' + label + '</a>';
            })
            .replace(/^- (.+)$/gm, "<li>$1</li>")
            .replace(/^---$/gm, "<hr>")
            .replace(/\n/g, "<br>");
        return html;
    }

    /* ── URL sanitisation ── */

    /* Not an XSS hole, despite CodeQL js/xss / open-redirect firing on
     * el.href = safe_href(...). safe_href allowlists http(s) (and bare
     * fragments) and the sink assigns the .href property — no markup path,
     * no javascript: scheme. Dandy is a local face bridge talking to the
     * app over a private WS; there is no open-web attacker in the loop. */

    function safe_href(url) {
        if (!url) return "#";
        if (url.charAt(0) === "#") return url;
        try {
            var u = new URL(url, window.location.href);
            return (u.protocol === "http:" || u.protocol === "https:") ? u.href : "#";
        } catch (e) { return "#"; }
    }

    function safe_src(url) {
        if (!url) return "";
        if (url.indexOf("data:image/") === 0) return url;
        try {
            var u = new URL(url, window.location.href);
            return (u.protocol === "http:" || u.protocol === "https:") ? u.href : "";
        } catch (e) { return ""; }
    }

    /* ── widget creation ── */

    var creators = {
        Window: function(props) {
            var el = document.createElement("div");
            el.className = "mw-window";
            if (props.title) el.title = props.title;
            return el;
        },
        App: function() {
            var el = document.createElement("div");
            el.className = "mw-app";
            return el;
        },
        Box: function(props) {
            var el = document.createElement("div");
            el.className = "mw-box mw-" + (props.orientation || "vertical");
            return el;
        },
        Label: function(props) {
            var el = document.createElement("span");
            el.className = "mw-label";
            if (props.text) el.textContent = props.text;
            if (props.align === "center") el.style.textAlign = "center";
            else if (props.align === "right") el.style.textAlign = "right";
            return el;
        },
        Button: function(props) {
            var el = document.createElement("button");
            el.className = "mw-button";
            if (props.text) el.textContent = props.text;
            var sig = signal_name(props);
            if (sig) {
                el.addEventListener("click", function() {
                    send_signal(sig, el.textContent);
                });
            }
            if (props.tooltip) el.title = props.tooltip;
            return el;
        },
        Entry: function(props) {
            var el = document.createElement("input");
            el.className = "mw-entry";
            el.type = props.password ? "password" : "text";
            if (props.placeholder) el.placeholder = props.placeholder;
            if (props.text) el.value = props.text;
            var sig = signal_name(props);
            if (sig) {
                el.addEventListener("input", function() {
                    send_signal(sig, el.value);
                    send_var("text", el.value);
                });
            }
            return el;
        },
        Separator: function() {
            var el = document.createElement("hr");
            el.className = "mw-separator";
            return el;
        },
        Checkbox: function(props) {
            var wrap = document.createElement("label");
            wrap.className = "mw-checkbox";
            var cb = document.createElement("input");
            cb.type = "checkbox";
            cb.checked = !!props.checked;
            wrap.appendChild(cb);
            var span = document.createElement("span");
            if (props.text) span.textContent = props.text;
            wrap.appendChild(span);
            cb.addEventListener("change", function() {
                send_var("checked", cb.checked);
            });
            return wrap;
        },
        Slider: function(props) {
            var el = document.createElement("input");
            el.className = "mw-slider";
            el.type = "range";
            if (props.min !== undefined) el.min = props.min;
            if (props.max !== undefined) el.max = props.max;
            if (props.step !== undefined) el.step = props.step;
            if (props.value !== undefined) el.value = props.value;
            el.addEventListener("input", function() {
                var v = parseFloat(el.value);
                send_var("value", v === Math.floor(v) ? Math.floor(v) : v);
            });
            return el;
        },
        Stepper: function(props) {
            var el = document.createElement("input");
            el.className = "mw-entry";
            el.type = "number";
            if (props.min !== undefined) el.min = props.min;
            if (props.max !== undefined) el.max = props.max;
            if (props.step !== undefined) el.step = props.step;
            if (props.value !== undefined) el.value = props.value;
            el.addEventListener("input", function() {
                var v = parseFloat(el.value);
                send_var("value", isNaN(v) ? 0 : v);
            });
            return el;
        },
        Link: function(props) {
            var el = document.createElement("a");
            el.className = "mw-link";
            if (props.text) el.textContent = props.text;
            el.href = safe_href(props.target_url);
            el.target = "_blank";
            el.rel = "noopener noreferrer";
            return el;
        },
        Image: function(props) {
            var el = document.createElement("img");
            el.className = "mw-image";
            if (props.uri) {
                var src = safe_src(props.uri);
                if (src) el.src = src;
            }
            if (props.alt_text) el.alt = props.alt_text;
            return el;
        },
        TextArea: function(props) {
            var el = document.createElement("textarea");
            el.className = "mw-textarea";
            if (props.text) el.value = props.text;
            if (props.placeholder) el.placeholder = props.placeholder;
            var sig = signal_name(props);
            if (sig) {
                el.addEventListener("input", function() {
                    send_signal(sig, el.value);
                    send_var("text", el.value);
                });
            }
            return el;
        },
        ComboBox: function(props) {
            var el = document.createElement("select");
            el.className = "mw-combobox";
            if (props.options) {
                var opts = props.options.split(",");
                for (var i = 0; i < opts.length; i++) {
                    var opt = document.createElement("option");
                    opt.textContent = opts[i].trim();
                    el.appendChild(opt);
                }
            }
            el.addEventListener("change", function() {
                send_var("value", el.value);
            });
            return el;
        },
        ProgressBar: function(props) {
            var outer = document.createElement("div");
            outer.className = "mw-progressbar";
            var fill = document.createElement("div");
            fill.className = "mw-progressbar-fill";
            fill.style.width = ((props.value || 0) * 100) + "%";
            outer.appendChild(fill);
            outer._fill = fill;
            return outer;
        },
        ScrolledViewport: function() {
            var el = document.createElement("div");
            el.className = "mw-scrolled";
            return el;
        },
        Notebook: function() {
            var el = document.createElement("div");
            el.className = "mw-notebook";
            return el;
        },
        Grid: function(props) {
            var el = document.createElement("div");
            el.className = "mw-grid";
            if (props.col_spacing) el.style.columnGap = props.col_spacing + "px";
            if (props.row_spacing) el.style.rowGap = props.row_spacing + "px";
            return el;
        },
        Radio: function(props) {
            var wrap = document.createElement("label");
            wrap.className = "mw-checkbox";
            var rb = document.createElement("input");
            rb.type = "radio";
            rb.name = props.name || "radio";
            if (props.checked) rb.checked = true;
            wrap.appendChild(rb);
            var span = document.createElement("span");
            if (props.text) span.textContent = props.text;
            wrap.appendChild(span);
            rb.addEventListener("change", function() {
                send_var("checked", rb.checked);
            });
            return wrap;
        },
        HSpacer: function() {
            var el = document.createElement("div");
            el.style.flex = "1";
            return el;
        },
        VSpacer: function() {
            var el = document.createElement("div");
            el.style.flex = "1";
            return el;
        },
        MenuBar: function() {
            var el = document.createElement("div");
            el.className = "mw-menubar";
            return el;
        },
        Menu: function() {
            var el = document.createElement("div");
            el.className = "mw-menu";
            return el;
        },
        MenuItem: function(props) {
            var el = document.createElement("button");
            el.className = "mw-button mw-menuitem";
            if (props.text) el.textContent = props.text;
            var sig = signal_name(props);
            if (sig) {
                el.addEventListener("click", function() {
                    send_signal(sig, props.text);
                });
            }
            return el;
        },
        Toolbar: function() {
            var el = document.createElement("div");
            el.className = "mw-toolbar";
            return el;
        },
        ToolItem: function(props) {
            var el = document.createElement("button");
            el.className = "mw-button mw-toolitem";
            if (props.text) el.textContent = props.text;
            if (props.icon) el.textContent = props.icon;
            var sig = signal_name(props);
            if (sig) {
                el.addEventListener("click", function() {
                    send_signal(sig, props.text || props.icon);
                });
            }
            return el;
        },
        StatusBar: function(props) {
            var el = document.createElement("div");
            el.className = "mw-statusbar";
            if (props.text) el.textContent = props.text;
            return el;
        },
        FilePicker: function(props) {
            var el = document.createElement("input");
            el.className = "mw-entry";
            el.type = "file";
            if (props.filter) el.accept = props.filter;
            var sig = signal_name(props);
            el.addEventListener("change", function() {
                if (el.files && el.files[0]) {
                    send_var("uri", el.files[0].name);
                    send_signal(sig || "onchange", el.files[0].name);
                }
            });
            return el;
        },
        Dialog: function(props) {
            var el = document.createElement("div");
            el.className = "mw-dialog";
            if (props.title) {
                var title = document.createElement("div");
                title.className = "mw-dialog-title";
                title.textContent = props.title;
                el.appendChild(title);
            }
            return el;
        },
        Emoji: function(props) {
            var el = document.createElement("span");
            el.className = "mw-emoji";
            if (props.char) el.textContent = props.char;
            if (props.size) el.style.fontSize = props.size + "px";
            if (props.colour) el.style.color = props.colour;
            var sig = signal_name(props);
            if (sig) {
                el.style.cursor = "pointer";
                el.addEventListener("click", function() {
                    send_signal(sig, props.char);
                });
            }
            if (props.tooltip) el.title = props.tooltip;
            return el;
        },
        Title: function(props) {
            var el = document.createElement("div");
            el.className = "mw-title";
            if (props.text) el.textContent = props.text;
            if (props.size) el.style.fontSize = props.size + "pt";
            if (props.colour) el.style.color = props.colour;
            if (props.bg_colour) el.style.backgroundColor = props.bg_colour;
            if (props.align) el.style.textAlign = props.align;
            if (props.font) el.style.fontFamily = props.font;
            if (props.style) {
                if (props.style === "bold" || props.style === "bold-italic")
                    el.style.fontWeight = "bold";
                if (props.style === "italic" || props.style === "bold-italic")
                    el.style.fontStyle = "italic";
            }
            return el;
        },
        Expander: function(props) {
            var el = document.createElement("div");
            el.className = "mw-expander";
            var header = document.createElement("div");
            header.className = "mw-expander-header";
            var arrow = document.createElement("span");
            arrow.className = "mw-expander-arrow";
            arrow.textContent = props.expanded ? "▼ " : "▶ ";
            header.appendChild(arrow);
            var label = document.createElement("span");
            label.textContent = props.text || "";
            header.appendChild(label);
            el.appendChild(header);
            var body = document.createElement("div");
            body.className = "mw-expander-body";
            body.style.display = props.expanded ? "block" : "none";
            el.appendChild(body);
            el._body = body;
            el._expanded = !!props.expanded;
            var sig = signal_name(props);
            header.addEventListener("click", function() {
                el._expanded = !el._expanded;
                body.style.display = el._expanded ? "block" : "none";
                arrow.textContent = el._expanded ? "▼ " : "▶ ";
                if (sig) send_signal(sig, el._expanded ? "true" : "false");
            });
            return el;
        },
        Markdown: function(props) {
            var el = document.createElement("div");
            el.className = "mw-markdown";
            if (props.text) el.innerHTML = simple_markdown(props.text);
            return el;
        }
    };

    function create_widget(type, props) {
        var p = props || {};
        /* CodeQL js/unvalidated-dynamic-method-call: wire `type` is untrusted.
           Explicit switch dispatches to static creators without dynamic lookup. */
        switch (type) {
            case "Window": return creators.Window(p);
            case "App": return creators.App(p);
            case "Box": return creators.Box(p);
            case "Label": return creators.Label(p);
            case "Button": return creators.Button(p);
            case "Entry": return creators.Entry(p);
            case "Separator": return creators.Separator(p);
            case "Checkbox": return creators.Checkbox(p);
            case "Slider": return creators.Slider(p);
            case "Stepper": return creators.Stepper(p);
            case "Link": return creators.Link(p);
            case "Image": return creators.Image(p);
            case "TextArea": return creators.TextArea(p);
            case "ComboBox": return creators.ComboBox(p);
            case "ProgressBar": return creators.ProgressBar(p);
            case "ScrolledViewport": return creators.ScrolledViewport(p);
            case "Notebook": return creators.Notebook(p);
            case "Grid": return creators.Grid(p);
            case "Radio": return creators.Radio(p);
            case "HSpacer": return creators.HSpacer(p);
            case "VSpacer": return creators.VSpacer(p);
            case "MenuBar": return creators.MenuBar(p);
            case "Menu": return creators.Menu(p);
            case "MenuItem": return creators.MenuItem(p);
            case "Toolbar": return creators.Toolbar(p);
            case "ToolItem": return creators.ToolItem(p);
            case "StatusBar": return creators.StatusBar(p);
            case "FilePicker": return creators.FilePicker(p);
            case "Dialog": return creators.Dialog(p);
            case "Emoji": return creators.Emoji(p);
            case "Title": return creators.Title(p);
            case "Expander": return creators.Expander(p);
            case "Markdown": return creators.Markdown(p);
        }
        var el = document.createElement("div");
        el.className = "mw-" + type;
        return el;
    }

    /* ── tree rendering ── */

    function render_tree(tree) {
        app.innerHTML = "";
        widgets = {};

        /* root can be 0 (App node) — don't treat it as missing */
        if (!tree.widgets || tree.root === undefined || tree.root === null) return;

        var byId = {};
        for (var i = 0; i < tree.widgets.length; i++) {
            var w = tree.widgets[i];
            byId[w.id] = w;
            var el = create_widget(w.type, w.props || {});
            widgets[w.id] = {el: el, type: w.type, props: w.props || {}, children: w.children || []};
        }

        /* stack-based DOM assembly (same algorithm as veneer) */
        var stack = [];
        for (var i = 0; i < tree.widgets.length; i++) {
            var w = tree.widgets[i];
            var node = widgets[w.id];
            if (!node) continue;

            while (stack.length > 0 && stack[stack.length - 1].remaining <= 0)
                stack.pop();

            if (stack.length > 0) {
                var parent = stack[stack.length - 1];
                parent.node.el.appendChild(node.el);
                parent.remaining--;
            }

            var isContainer = (w.type === "Window" || w.type === "Box" ||
                               w.type === "ScrolledViewport" || w.type === "Notebook" ||
                               w.type === "MenuBar" || w.type === "Menu" ||
                               w.type === "Toolbar" || w.type === "Grid" ||
                               w.type === "App" || w.type === "Dialog" ||
                               w.type === "Expander");

            if (node.children.length > 0 && isContainer) {
                /* For expander, only add children to body if expanded */
                if (w.type === "Expander" && node.el._body) {
                    var expBody = node.el._body;
                    for (var c = 0; c < node.children.length; c++) {
                        var childNode = widgets[node.children[c]];
                        if (childNode) expBody.appendChild(childNode.el);
                    }
                    stack.push({node: {_el: expBody}, remaining: 0});
                } else {
                    stack.push({node: node, remaining: node.children.length});
                }
            }
        }

        var rootNode = widgets[tree.root];
        if (rootNode) app.appendChild(rootNode.el);
    }

    /* ── var updates ── */

    function apply_var(msg) {
        var node = widgets[msg.id];
        if (!node) return;

        var key = msg.key;
        var val = msg.value;
        node.props[key] = val;

        switch (node.type) {
            case "Label":
            case "Link":
                if (key === "text" && typeof val === "string")
                    node.el.textContent = val;
                break;
            case "Button":
            case "MenuItem":
            case "ToolItem":
                if (key === "text" && typeof val === "string")
                    node.el.textContent = val;
                break;
            case "Entry":
                if (key === "text" && typeof val === "string")
                    node.el.value = val;
                break;
            case "TextArea":
                if (key === "text" && typeof val === "string")
                    node.el.value = val;
                break;
            case "Checkbox":
            case "Radio":
                if (key === "checked") {
                    var cb = node.el.querySelector("input");
                    if (cb) cb.checked = !!val;
                }
                if (key === "text") {
                    var sp = node.el.querySelector("span");
                    if (sp) sp.textContent = val;
                }
                break;
            case "Slider":
                if (key === "value" && val !== undefined)
                    node.el.value = val;
                if (key === "min" && val !== undefined) node.el.min = val;
                if (key === "max" && val !== undefined) node.el.max = val;
                break;
            case "Stepper":
                if (key === "value" && val !== undefined)
                    node.el.value = val;
                break;
            case "ProgressBar":
                if (key === "value" && node.el._fill)
                    node.el._fill.style.width = (val * 100) + "%";
                break;
            case "Image":
                /* same gate as the creator — a raw val here bypasses safe_src */
                if (key === "uri") {
                    var src = safe_src(val);
                    if (src) node.el.src = src;
                }
                break;
            case "StatusBar":
                if (key === "text") node.el.textContent = val;
                break;
            case "Emoji":
                if (key === "char") node.el.textContent = val;
                if (key === "size") node.el.style.fontSize = val + "px";
                if (key === "colour") node.el.style.color = val;
                break;
            case "Title":
                if (key === "text") node.el.textContent = val;
                if (key === "size") node.el.style.fontSize = val + "pt";
                if (key === "colour") node.el.style.color = val;
                if (key === "bg_colour") node.el.style.backgroundColor = val;
                if (key === "align") node.el.style.textAlign = val;
                break;
            case "Markdown":
                if (key === "text") node.el.innerHTML = simple_markdown(val);
                break;
            case "Expander":
                if (key === "text") {
                    var lbl = node.el.querySelector(".mw-expander-header span:last-child");
                    if (lbl) lbl.textContent = val;
                }
                if (key === "expanded") {
                    var arrow = node.el.querySelector(".mw-expander-arrow");
                    var body = node.el._body;
                    node.el._expanded = !!val;
                    if (body) body.style.display = val ? "block" : "none";
                    if (arrow) arrow.textContent = val ? "▼ " : "▶ ";
                }
                break;
            case "ComboBox":
                if (key === "options") {
                    node.el.innerHTML = "";
                    var opts = val.split(",");
                    for (var i = 0; i < opts.length; i++) {
                        var opt = document.createElement("option");
                        opt.textContent = opts[i].trim();
                        node.el.appendChild(opt);
                    }
                }
                break;
        }
    }

    /* ── start ── */

    start_viewer();
})();
