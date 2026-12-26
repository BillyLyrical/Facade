/* dandy client — renders facade widget trees as HTML in a WebKit view.
 *
 * Transport is the WebKit script-message bridge, not WebSocket:
 *   C → JS  window.__dandy_recv({type:...})
 *   JS → C  webkit.messageHandlers.dandy.postMessage({type:...})
 * Message shapes are the same JSON objects the WS client used.
 */
(function() {
    "use strict";

    var app = document.getElementById("app");
    var widgets = {};

    function send(obj) {
        try {
            if (window.webkit && window.webkit.messageHandlers &&
                window.webkit.messageHandlers.dandy) {
                window.webkit.messageHandlers.dandy.postMessage(obj);
                return;
            }
        } catch (e) {}
    }

    /* ── server messages (C → JS) ── */

    function handle_msg(msg) {
        if (!msg || !msg.type) return;
        if (msg.type === "tree") render_tree(msg);
        else if (msg.type === "var") apply_var(msg);
        else if (msg.type === "css") apply_css(msg.value);
        else if (msg.type === "hide") {
            app.innerHTML = "";
            widgets = {};
        }
    }

    window.__dandy_recv = handle_msg;

    function apply_css(css) {
        var el = document.getElementById("dandy-css");
        if (!el) {
            el = document.createElement("style");
            el.id = "dandy-css";
            document.head.appendChild(el);
        }
        el.textContent = css || "";
    }

    /* ── client → server ── */

    function send_signal(name, value) {
        var msg = {type: "signal", name: name};
        if (value !== undefined) msg.value = value;
        send(msg);
    }

    function send_var(key, value) {
        send({type: "var", key: key, value: value});
    }

    function signal_name(props) {
        return props.onclick || props.onchange || props.signal;
    }

    /* muted is one look, shared by the builders and live apply_var so the
     * two cannot drift. style.css owns the colour via the .muted classes.
     * Vars arrive as JSON bools (default(false), send_var_bool) or as the
     * strings "true"/"false" — a non-empty "false" is truthy in JS. */
    function truthy(val) {
        return val === true || val === "true" || val === 1 || val === "1";
    }

    function apply_muted(el, val) {
        el.classList.toggle("muted", truthy(val));
    }

    function close_all_menus() {
        var open = document.querySelectorAll(".mw-menu.open");
        for (var i = 0; i < open.length; i++) open[i].classList.remove("open");
    }
    document.addEventListener("click", close_all_menus);

    /* ── simple markdown renderer ── */

    /* Inline pass on already-escaped text. Shared by prose and table cells. */
    function md_inline(s) {
        return s
            .replace(/\*\*(.+?)\*\*/g, "<strong>$1</strong>")
            .replace(/\*(.+?)\*/g, "<em>$1</em>")
            .replace(/`(.+?)`/g, "<code>$1</code>")
            .replace(/\[(.+?)\]\((.+?)\)/g, function(_m, label, url) {
                /* url is entity-escaped - decode &amp; before the scheme check
                 * so multi-param URLs resolve. Never splice url raw into the
                 * attribute (javascript: / quote breakout). Re-escape for attr. */
                var href = safe_href(url.replace(/&amp;/g, "&"))
                    .replace(/&/g, "&amp;").replace(/"/g, "&quot;");
                return '<a href="' + href + '" target="_blank" rel="noopener noreferrer">' + label + '</a>';
            });
    }

    /* GFM pipe tables as HTML. A proportional face needs real <table> layout;
     * monospace ASCII columns wreck body type. */
    function is_table_sep(line) {
        var t = line.trim();
        if (t.length < 3) return false;
        if (t.charAt(0) === '|') t = t.slice(1);
        if (t.charAt(t.length - 1) === '|') t = t.slice(0, -1);
        var parts = t.split('|');
        if (!parts.length) return false;
        for (var i = 0; i < parts.length; i++) {
            if (!/^:?-+:?$/.test(parts[i].trim())) return false;
        }
        return true;
    }

    function split_table_row(line) {
        var t = line.trim();
        if (t.charAt(0) === '|') t = t.slice(1);
        if (t.charAt(t.length - 1) === '|') t = t.slice(0, -1);
        var cells = [], cur = '', i;
        for (i = 0; i < t.length; i++) {
            if (t.charAt(i) === '\\' && t.charAt(i + 1) === '|') { cur += '|'; i++; }
            else if (t.charAt(i) === '|') { cells.push(cur); cur = ''; }
            else cur += t.charAt(i);
        }
        cells.push(cur);
        for (i = 0; i < cells.length; i++) cells[i] = cells[i].trim();
        return cells;
    }

    function table_aligns(sep_line) {
        var t = sep_line.trim();
        if (t.charAt(0) === '|') t = t.slice(1);
        if (t.charAt(t.length - 1) === '|') t = t.slice(0, -1);
        var parts = t.split('|'), out = [];
        for (var i = 0; i < parts.length; i++) {
            var p = parts[i].trim();
            if (p.charAt(0) === ':' && p.charAt(p.length - 1) === ':') out.push('center');
            else if (p.charAt(p.length - 1) === ':') out.push('right');
            else out.push('left');
        }
        return out;
    }

    function table_row_html(tag, cells, aligns) {
        var h = '<tr>';
        for (var i = 0; i < cells.length; i++) {
            var a = aligns[i] || 'left';
            h += '<' + tag + ' style="text-align:' + a + '">' +
                md_inline(cells[i]) + '</' + tag + '>';
        }
        return h + '</tr>';
    }

    /* Consume a GFM table at escaped lines[i]; returns { html, next }. */
    function render_table(lines, i) {
        var aligns = table_aligns(lines[i + 1]);
        var html = '<table><thead>' +
            table_row_html('th', split_table_row(lines[i]), aligns) +
            '</thead><tbody>';
        var j = i + 2;
        while (j < lines.length && lines[j].indexOf('|') !== -1 &&
               !/^\s*$/.test(lines[j])) {
            html += table_row_html('td', split_table_row(lines[j]), aligns);
            j++;
        }
        return { html: html + '</tbody></table>', next: j };
    }

    function simple_markdown(text) {
        var esc = text
            .replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
        var lines = esc.split('\n');
        var html = '';
        var para = [];

        function flush_para() {
            if (!para.length) return;
            html += '<p>' + md_inline(para.join('\n')).replace(/\n/g, '<br>') + '</p>';
            para = [];
        }

        for (var i = 0; i < lines.length; i++) {
            var line = lines[i];
            var m;

            if (/^\s*$/.test(line)) {
                flush_para();
                continue;
            }
            if (line.indexOf('|') !== -1 && i + 1 < lines.length &&
                lines[i + 1].indexOf('|') !== -1 && is_table_sep(lines[i + 1])) {
                flush_para();
                var tbl = render_table(lines, i);
                html += tbl.html;
                i = tbl.next - 1;
                continue;
            }
            if ((m = line.match(/^### (.+)$/))) {
                flush_para();
                html += '<h3>' + md_inline(m[1]) + '</h3>';
                continue;
            }
            if ((m = line.match(/^## (.+)$/))) {
                flush_para();
                html += '<h2>' + md_inline(m[1]) + '</h2>';
                continue;
            }
            if ((m = line.match(/^# (.+)$/))) {
                flush_para();
                html += '<h1>' + md_inline(m[1]) + '</h1>';
                continue;
            }
            if (/^(-{3,}|\*{3,}|_{3,})\s*$/.test(line)) {
                flush_para();
                html += '<hr>';
                continue;
            }
            if ((m = line.match(/^- (.+)$/))) {
                flush_para();
                html += '<li>' + md_inline(m[1]) + '</li>';
                continue;
            }
            para.push(line);
        }
        flush_para();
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
            apply_muted(el, props.muted);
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
            apply_muted(el, props.muted);
            el.addEventListener("change", function() {
                send_var("value", el.value);
                var sig = signal_name(props);
                if (sig) send_signal(sig, el.value);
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
        Menu: function(props) {
            var el = document.createElement("div");
            el.className = "mw-menu";
            var lbl = document.createElement("button");
            lbl.type = "button";
            lbl.className = "mw-menu-label";
            lbl.textContent = props.text || "";
            if (props.tooltip) el.title = props.tooltip;
            var pop = document.createElement("div");
            pop.className = "mw-menu-popup";
            el.appendChild(lbl);
            el.appendChild(pop);
            el._popup = pop;
            lbl.addEventListener("click", function(ev) {
                ev.stopPropagation();
                var open = el.classList.contains("open");
                close_all_menus();
                if (!open) el.classList.add("open");
            });
            return el;
        },
        MenuItem: function(props) {
            if (props.hint === "separator") {
                var sep = document.createElement("div");
                sep.className = "mw-menu-sep";
                return sep;
            }
            var el = document.createElement("button");
            el.type = "button";
            el.className = "mw-button mw-menuitem";
            if (props.text) el.textContent = props.text;
            if (props.icon && !props.text) el.textContent = props.icon;
            if (props.bold) el.style.fontWeight = "bold";
            apply_muted(el, props.muted);
            if (props.checked) el.setAttribute("aria-checked", "true");
            var sig = signal_name(props);
            if (sig) {
                el.addEventListener("click", function(ev) {
                    ev.stopPropagation();
                    close_all_menus();
                    send_signal(sig, props.text || props.icon || "");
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
            /* Path + signal are sent from dandy.c's run-file-chooser
             * (absolute path; the File API only exposes the basename).
             * This change handler is UI-only. */
            el.addEventListener("change", function() {
                if (el.files && el.files[0])
                    el.title = el.files[0].name;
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
                } else if (w.type === "Menu" && node.el._popup) {
                    /* Dropdown rows live in the popup, not the label row */
                    stack.push({node: {el: node.el._popup}, remaining: node.children.length});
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

        /* muted is cross-cutting — any widget can carry it — so it is
         * handled here rather than in the per-type switch below. */
        if (key === "muted") {
            apply_muted(node.el, val);
            return;
        }

        switch (node.type) {
            case "Window":
                if (key === "title" && typeof val === "string")
                    document.title = val;
                break;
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
                if (key === "text")
                    node.el.innerHTML = simple_markdown(val);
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
})();
