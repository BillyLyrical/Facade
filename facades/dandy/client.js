/* dandy client — renders masque widget trees as HTML via WebSocket */

(function() {
    "use strict";

    var ws = null;
    var widgets = {};
    var app = document.getElementById("app");
    var status = document.getElementById("status");

    function ws_connect() {
        var proto = location.protocol === "https:" ? "wss:" : "ws:";
        ws = new WebSocket(proto + "//" + location.host + "/ws");

        ws.onopen = function() {
            status.textContent = "connected";
            status.className = "connected";
        };

        ws.onclose = function() {
            status.textContent = "disconnected — reconnecting…";
            status.className = "error";
            setTimeout(ws_connect, 2000);
        };

        ws.onerror = function() {
            status.className = "error";
        };

        ws.onmessage = function(ev) {
            var msg;
            try { msg = JSON.parse(ev.data); } catch(e) { return; }
            if (msg.type === "tree") render_tree(msg);
            else if (msg.type === "var") apply_var(msg);
            else if (msg.type === "css") apply_css(msg.value);
        };
    }

    /* ── CSS injection ── */

    function apply_css(css) {
        var existing = document.getElementById("masque-css");
        if (existing) existing.remove();
        var style = document.createElement("style");
        style.id = "masque-css";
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
            .replace(/\[(.+?)\]\((.+?)\)/g, '<a href="$2" target="_blank">$1</a>')
            .replace(/^- (.+)$/gm, "<li>$1</li>")
            .replace(/^---$/gm, "<hr>")
            .replace(/\n/g, "<br>");
        return html;
    }

    /* ── widget creation ── */

    var creators = {
        window: function(props) {
            var el = document.createElement("div");
            el.className = "mw-window";
            if (props.title) el.title = props.title;
            return el;
        },
        app: function() {
            var el = document.createElement("div");
            el.className = "mw-app";
            return el;
        },
        box: function(props) {
            var el = document.createElement("div");
            el.className = "mw-box mw-" + (props.orientation || "vertical");
            return el;
        },
        label: function(props) {
            var el = document.createElement("span");
            el.className = "mw-label";
            if (props.text) el.textContent = props.text;
            if (props.alignment === "center") el.style.textAlign = "center";
            else if (props.alignment === "right") el.style.textAlign = "right";
            return el;
        },
        button: function(props) {
            var el = document.createElement("button");
            el.className = "mw-button";
            if (props.text) el.textContent = props.text;
            if (props.signal) {
                el.addEventListener("click", function() {
                    send_signal(props.signal, el.textContent);
                });
            }
            if (props.tooltip) el.title = props.tooltip;
            return el;
        },
        entry: function(props) {
            var el = document.createElement("input");
            el.className = "mw-entry";
            el.type = props.password ? "password" : "text";
            if (props.placeholder) el.placeholder = props.placeholder;
            if (props.text) el.value = props.text;
            if (props.signal) {
                el.addEventListener("input", function() {
                    send_signal(props.signal, el.value);
                    send_var("text", el.value);
                });
            }
            return el;
        },
        separator: function() {
            var el = document.createElement("hr");
            el.className = "mw-separator";
            return el;
        },
        checkbox: function(props) {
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
        slider: function(props) {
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
        stepper: function(props) {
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
        link: function(props) {
            var el = document.createElement("a");
            el.className = "mw-link";
            if (props.text) el.textContent = props.text;
            el.href = props.target_url || "#";
            el.target = "_blank";
            return el;
        },
        image: function(props) {
            var el = document.createElement("img");
            el.className = "mw-image";
            if (props.uri) el.src = props.uri;
            if (props.alt_text) el.alt = props.alt_text;
            return el;
        },
        textarea: function(props) {
            var el = document.createElement("textarea");
            el.className = "mw-textarea";
            if (props.text) el.value = props.text;
            if (props.placeholder) el.placeholder = props.placeholder;
            if (props.signal) {
                el.addEventListener("input", function() {
                    send_signal(props.signal, el.value);
                    send_var("text", el.value);
                });
            }
            return el;
        },
        combobox: function(props) {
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
        progressbar: function(props) {
            var outer = document.createElement("div");
            outer.className = "mw-progressbar";
            var fill = document.createElement("div");
            fill.className = "mw-progressbar-fill";
            fill.style.width = ((props.value || 0) * 100) + "%";
            outer.appendChild(fill);
            outer._fill = fill;
            return outer;
        },
        scrolled: function() {
            var el = document.createElement("div");
            el.className = "mw-scrolled";
            return el;
        },
        notebook: function() {
            var el = document.createElement("div");
            el.className = "mw-notebook";
            return el;
        },
        grid: function(props) {
            var el = document.createElement("div");
            el.className = "mw-grid";
            if (props.col_spacing) el.style.columnGap = props.col_spacing + "px";
            if (props.row_spacing) el.style.rowGap = props.row_spacing + "px";
            return el;
        },
        radio: function(props) {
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
        hspacer: function() {
            var el = document.createElement("div");
            el.style.flex = "1";
            return el;
        },
        vspacer: function() {
            var el = document.createElement("div");
            el.style.flex = "1";
            return el;
        },
        menubar: function() {
            var el = document.createElement("div");
            el.className = "mw-menubar";
            return el;
        },
        menu: function() {
            var el = document.createElement("div");
            el.className = "mw-menu";
            return el;
        },
        menuitem: function(props) {
            var el = document.createElement("button");
            el.className = "mw-button mw-menuitem";
            if (props.text) el.textContent = props.text;
            if (props.signal) {
                el.addEventListener("click", function() {
                    send_signal(props.signal, props.text);
                });
            }
            return el;
        },
        toolbar: function() {
            var el = document.createElement("div");
            el.className = "mw-toolbar";
            return el;
        },
        toolitem: function(props) {
            var el = document.createElement("button");
            el.className = "mw-button mw-toolitem";
            if (props.text) el.textContent = props.text;
            if (props.icon) el.textContent = props.icon;
            if (props.signal) {
                el.addEventListener("click", function() {
                    send_signal(props.signal, props.text || props.icon);
                });
            }
            return el;
        },
        statusbar: function(props) {
            var el = document.createElement("div");
            el.className = "mw-statusbar";
            if (props.text) el.textContent = props.text;
            return el;
        },
        filepicker: function(props) {
            var el = document.createElement("input");
            el.className = "mw-entry";
            el.type = "file";
            if (props.filter) el.accept = props.filter;
            el.addEventListener("change", function() {
                if (el.files && el.files[0]) {
                    send_var("uri", el.files[0].name);
                    send_signal(props.signal || "onchange", el.files[0].name);
                }
            });
            return el;
        },
        dialog: function(props) {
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
        emoji: function(props) {
            var el = document.createElement("span");
            el.className = "mw-emoji";
            if (props.char) el.textContent = props.char;
            if (props.size) el.style.fontSize = props.size + "px";
            if (props.colour) el.style.color = props.colour;
            if (props.signal) {
                el.style.cursor = "pointer";
                el.addEventListener("click", function() {
                    send_signal(props.signal, props.char);
                });
            }
            if (props.tooltip) el.title = props.tooltip;
            return el;
        },
        title: function(props) {
            var el = document.createElement("div");
            el.className = "mw-title";
            if (props.text) el.textContent = props.text;
            if (props.size) el.style.fontSize = props.size + "pt";
            if (props.colour) el.style.color = props.colour;
            if (props.bg_colour) el.style.backgroundColor = props.bg_colour;
            if (props.alignment) el.style.textAlign = props.alignment;
            if (props.font) el.style.fontFamily = props.font;
            if (props.style) {
                if (props.style === "bold" || props.style === "bold-italic")
                    el.style.fontWeight = "bold";
                if (props.style === "italic" || props.style === "bold-italic")
                    el.style.fontStyle = "italic";
            }
            return el;
        },
        expander: function(props) {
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
            header.addEventListener("click", function() {
                el._expanded = !el._expanded;
                body.style.display = el._expanded ? "block" : "none";
                arrow.textContent = el._expanded ? "▼ " : "▶ ";
                if (props.signal) send_signal(props.signal, el._expanded ? "true" : "false");
            });
            return el;
        },
        markdown: function(props) {
            var el = document.createElement("div");
            el.className = "mw-markdown";
            if (props.text) el.innerHTML = simple_markdown(props.text);
            return el;
        }
    };

    function create_widget(type, props) {
        var fn = creators[type];
        if (fn) return fn(props || {});
        var el = document.createElement("div");
        el.className = "mw-" + type;
        return el;
    }

    /* ── tree rendering ── */

    function render_tree(tree) {
        app.innerHTML = "";
        widgets = {};

        if (!tree.widgets || !tree.root) return;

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

            var isContainer = (w.type === "window" || w.type === "box" ||
                               w.type === "scrolled" || w.type === "notebook" ||
                               w.type === "menubar" || w.type === "menu" ||
                               w.type === "toolbar" || w.type === "grid" ||
                               w.type === "app" || w.type === "dialog" ||
                               w.type === "expander");

            if (node.children.length > 0 && isContainer) {
                /* For expander, only add children to body if expanded */
                if (w.type === "expander" && node.el._body) {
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
            case "label":
            case "link":
                if (key === "text" && typeof val === "string")
                    node.el.textContent = val;
                break;
            case "button":
            case "menuitem":
            case "toolitem":
                if (key === "text" && typeof val === "string")
                    node.el.textContent = val;
                break;
            case "entry":
                if (key === "text" && typeof val === "string")
                    node.el.value = val;
                break;
            case "textarea":
                if (key === "text" && typeof val === "string")
                    node.el.value = val;
                break;
            case "checkbox":
            case "radio":
                if (key === "checked") {
                    var cb = node.el.querySelector("input");
                    if (cb) cb.checked = !!val;
                }
                if (key === "text") {
                    var sp = node.el.querySelector("span");
                    if (sp) sp.textContent = val;
                }
                break;
            case "slider":
                if (key === "value" && val !== undefined)
                    node.el.value = val;
                if (key === "min" && val !== undefined) node.el.min = val;
                if (key === "max" && val !== undefined) node.el.max = val;
                break;
            case "stepper":
                if (key === "value" && val !== undefined)
                    node.el.value = val;
                break;
            case "progressbar":
                if (key === "value" && node.el._fill)
                    node.el._fill.style.width = (val * 100) + "%";
                break;
            case "image":
                if (key === "uri") node.el.src = val;
                break;
            case "statusbar":
                if (key === "text") node.el.textContent = val;
                break;
            case "emoji":
                if (key === "char") node.el.textContent = val;
                if (key === "size") node.el.style.fontSize = val + "px";
                if (key === "colour") node.el.style.color = val;
                break;
            case "title":
                if (key === "text") node.el.textContent = val;
                if (key === "size") node.el.style.fontSize = val + "pt";
                if (key === "colour") node.el.style.color = val;
                if (key === "bg_colour") node.el.style.backgroundColor = val;
                if (key === "alignment") node.el.style.textAlign = val;
                break;
            case "markdown":
                if (key === "text") node.el.innerHTML = simple_markdown(val);
                break;
            case "expander":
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
            case "combobox":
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

    ws_connect();
})();
