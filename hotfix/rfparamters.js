
var g_rfTimer = null;
var g_rfRendered = false;
var g_rfData = {};

var g_rfLabel = {
    zh_cn: {
        tech: "网络制式", oper: "运营商", band: "频段", arfcn: "NR-ARFCN",
        pci: "PCI", cellid: "小区标识", tac: "TAC",
        mccmnc: "MCC / MNC", lvl: "信号等级",
        ss_rsrp: "SS-RSRP", ss_rsrq: "SS-RSRQ", ss_sinr: "SS-SINR",
        csi_rsrp: "CSI-RSRP", csi_rsrq: "CSI-RSRQ", csi_sinr: "CSI-SINR",
        qci: "QCI", qci_req: "QCI（请求）",
        dl: "下行速率（网络分配）", ul: "上行速率（网络分配）",
        prec: "优先级", delay: "时延等级", rel: "可靠性等级",
        peak: "峰值速率", mean: "平均速率",
        apn: "APN", ip4: "IPv4 地址", ip6: "IPv6 地址",
        dns1: "DNS 1", dns2: "DNS 2", mtu: "MTU", dev: "数据接口",
        pdn: "PDP 上下文",
        raw_qos: "AT+CGEQOSRDP=1", raw_req: "AT+CGQREQ?", raw_neg: "AT+CGEQNEG=1",
        raw_cereg: "AT+CEREG?"
    },
    en_us: {
        tech: "Technology", oper: "Operator", band: "Band", arfcn: "NR-ARFCN",
        pci: "PCI", cellid: "Cell identity", tac: "TAC",
        mccmnc: "MCC / MNC", lvl: "Signal level",
        ss_rsrp: "SS-RSRP", ss_rsrq: "SS-RSRQ", ss_sinr: "SS-SINR",
        csi_rsrp: "CSI-RSRP", csi_rsrq: "CSI-RSRQ", csi_sinr: "CSI-SINR",
        qci: "QCI", qci_req: "QCI (requested)",
        dl: "DL rate (network AMBR)", ul: "UL rate (network AMBR)",
        prec: "Precedence", delay: "Delay class", rel: "Reliability class",
        peak: "Peak rate", mean: "Mean rate",
        apn: "APN", ip4: "IPv4 address", ip6: "IPv6 address",
        dns1: "DNS 1", dns2: "DNS 2", mtu: "MTU", dev: "Data interface",
        pdn: "PDP contexts",
        raw_qos: "AT+CGEQOSRDP=1", raw_req: "AT+CGQREQ?", raw_neg: "AT+CGEQNEG=1",
        raw_cereg: "AT+CEREG?"
    }
};

var g_rfGroups = [
    { t: { zh_cn: "服务小区", en_us: "Serving cell" },
      rows: ["tech", "oper", "band", "arfcn", "pci", "cellid", "tac", "mccmnc", "lvl"],
      srows: ["tech", "band", "pci", "lvl"] },
    { t: { zh_cn: "信号质量", en_us: "Signal quality" },
      rows: ["ss_rsrp", "ss_rsrq", "ss_sinr", "csi_rsrp", "csi_rsrq", "csi_sinr"],
      srows: ["ss_rsrp", "ss_rsrq", "ss_sinr"] },
    { t: { zh_cn: "QoS（网络分配）", en_us: "QoS (network assigned)" },
      rows: ["qci", "qci_req", "dl", "ul", "prec", "delay", "rel", "peak", "mean"],
      srows: ["qci", "dl", "ul"] },
    { t: { zh_cn: "数据承载", en_us: "Data bearer" },
      rows: ["apn", "ip4", "ip6", "dns1", "dns2", "mtu", "dev", "pdn"],
      srows: null },
    { t: { zh_cn: "原始 AT 响应", en_us: "Raw AT responses" },
      rows: ["raw_qos", "raw_req", "raw_neg", "raw_cereg"],
      srows: null }
];

function rfMode() { return (typeof v510UiMode === "function") ? v510UiMode() : "simple"; }
function rfRows(g) {
    var r = (rfMode() === "full") ? g.rows : g.srows;
    return (r && r.length) ? r : null;
}

function rfEn() { return (typeof g_currentLang !== "undefined" && g_currentLang === "en_us"); }
function rfL(k) { var t = g_rfLabel[rfEn() ? "en_us" : "zh_cn"]; return t[k] || k; }
function rfU(zh, en) { return rfEn() ? en : zh; }

/* ★ 2026-12-12：R106 的数据源是 ctl 的 /do/rf（dbus-send + AT 现算），
   字段名是扁平的；这里把 sz50air 那套 mnet_* 名字映射过来，页面其余部分不用动。 */
var RF_KEYMAP = {
    mnet_tech: "tech", mnet_operator_name: "oper", mnet_cops_name: "oper",
    mnet_wnw_band: "band", mnet_wnw_arfcn: "arfcn", mnet_wnw_pci: "pci",
    mnet_nr_cellid: "cellid", mnet_eci_hex: "cellid",
    mnet_tac: "tac", mnet_tac_hex: "",
    mnet_mcc: "mcc", mnet_mnc: "mnc",
    mnet_sig_level: "lvl",
    mnet_ss_rsrp: "ss_rsrp", mnet_ss_rsrq: "ss_rsrq", mnet_ss_sinr: "ss_sinr",
    mnet_csi_rsrp: "csi_rsrp", mnet_csi_rsrq: "csi_rsrq", mnet_csi_sinr: "csi_sinr",
    mnet_qos_cid: "", mnet_qos_qci: "qci", mnet_qos_qci_req: "qci_req",
    mnet_qos_dl_kbps: "dl", mnet_qos_ul_kbps: "ul", mnet_qos_raw: "raw_qos",
    mnet_qos_prec: "prec", mnet_qos_delay: "delay", mnet_qos_rel: "rel",
    mnet_qos_peak: "peak", mnet_qos_mean: "mean", mnet_qos_gprs: "raw_req", mnet_qos_neg: "raw_neg",
    mnet_pdn_apn: "apn", mnet_pdn_ip4: "ip4", mnet_pdn_ip6: "ip6",
    mnet_pdn_dns1: "dns1", mnet_pdn_dns2: "dns2",
    mnet_pdn_mtu: "mtu", mnet_data_dev: "dev", mnet_pdn_list: "pdn",
    mnet_cereg_raw: "raw_cereg", mnet_rf_at_ts: ""
};

function rfD(k) {
    var key = RF_KEYMAP.hasOwnProperty(k) ? RF_KEYMAP[k] : k;
    if (!key) { return ""; }
    var v = g_rfData[key];
    return (v === undefined || v === null || v === "") ? "" : String(v);
}

function rfKbps(v) {
    var n = parseInt(v, 10);
    if (isNaN(n) || n <= 0) return "";
    if (n >= 1000000) return (n / 1000000).toFixed(2) + " Gbps";
    if (n >= 1000) return (n / 1000).toFixed(0) + " Mbps";
    return n + " kbps";
}

function rfLvl(w) {
    var m = { perfect: ["极好", "excellent"], great: ["很好", "great"],
              good: ["好", "good"], general: ["一般", "fair"], poor: ["弱", "poor"] };
    if (!w) return "";
    if (m[w]) return rfEn() ? m[w][1] : m[w][0];
    return w;
}

function rfLabelOf(k) {
    var nr = String(rfD("mnet_tech")).toLowerCase() === "nr";
    if (k === "qci") {
        return nr ? rfU("5QI（网络分配）", "5QI (allocated)") : rfU("QCI（网络分配）", "QCI (allocated)");
    }
    if (k === "qci_req") {
        return nr ? rfU("5QI（终端请求）", "5QI (requested)") : rfU("QCI（终端请求）", "QCI (requested)");
    }
    if (nr) return rfL(k);
    var map = { ss_rsrp: "RSRP", ss_rsrq: "RSRQ", ss_sinr: "SINR" };
    if (map[k]) return map[k];
    if (k === "csi_rsrp" || k === "csi_rsrq" || k === "csi_sinr") return "";
    return rfL(k);
}

function rfVal(key) {
    var v, n = "";
    switch (key) {
    case "tech":
        v = rfD("mnet_tech");

        if (v && v.toLowerCase() === "nr") v = "5G NR";
        else if (v && v.toLowerCase() === "lte") v = "4G LTE";
        return { v: v };
    case "oper":
        return { v: rfD("mnet_operator_name") || rfD("mnet_cops_name") };
    case "band":
        v = rfD("mnet_wnw_band");
        if (!v) return { v: "" };
        return { v: (String(rfD("mnet_tech")).toLowerCase() === "nr" ? "n" : "B") + v };
    case "arfcn": return { v: rfD("mnet_wnw_arfcn") };
    case "pci":   return { v: rfD("mnet_wnw_pci") };
    case "cellid": return { v: rfD("mnet_nr_cellid") || rfD("mnet_eci_hex") };
    case "tac":
        v = rfD("mnet_tac");
        n = rfD("mnet_tac_hex") ? ("0x" + rfD("mnet_tac_hex")) : "";
        return { v: v, n: n };
    case "mccmnc": {
        var a = rfD("mnet_mcc"), b = rfD("mnet_mnc");
        return { v: (a && b) ? (a + " / " + b) : "" };
    }
    case "lvl": return { v: rfLvl(rfD("mnet_sig_level")) };
    case "ss_rsrp": return { v: rfD("mnet_ss_rsrp") ? rfD("mnet_ss_rsrp") + " dBm" : "" };
    case "ss_rsrq": {

        v = rfD("mnet_ss_rsrq");
        if (!v || v === "0") return { v: "", n: rfU("未上报", "not reported") };
        return { v: v + " dB" };
    }
    case "ss_sinr": return { v: rfD("mnet_ss_sinr") ? rfD("mnet_ss_sinr") + " dB" : "" };
    case "csi_rsrp":
        v = rfD("mnet_csi_rsrp");
        return { v: (v && v !== "0") ? v + " dBm" : "", n: (!v || v === "0") ? rfU("未上报", "not reported") : "" };
    case "csi_rsrq":
        v = rfD("mnet_csi_rsrq");
        return { v: (v && v !== "0") ? v + " dB" : "", n: (!v || v === "0") ? rfU("未上报", "not reported") : "" };
    case "csi_sinr":
        v = rfD("mnet_csi_sinr");
        return { v: (v && v !== "0") ? v + " dB" : "", n: (!v || v === "0") ? rfU("未上报", "not reported") : "" };
    case "qci":
        v = rfD("mnet_qos_qci");
        if (!v) return { v: "" };
        return { v: v, n: "" };
    case "qci_req":
        return { v: rfD("mnet_qos_qci_req"),
                 n: rfU("5QI 即 5G 的 QoS 等级标识，对应 4G 的 QCI", "5QI is the 5G counterpart of QCI") };
    case "dl": {
        var k1 = rfD("mnet_qos_dl_kbps");

        return { v: rfKbps(k1), n: k1 ? (k1 + " kbps · AMBR") : "" };
    }
    case "ul": {
        var k2 = rfD("mnet_qos_ul_kbps");
        return { v: rfKbps(k2), n: k2 ? (k2 + " kbps · AMBR") : "" };
    }
    case "prec": return { v: rfD("mnet_qos_prec"), n: rfU("0 = 最高", "0 = highest") };
    case "delay": return { v: rfD("mnet_qos_delay") };
    case "rel": return { v: rfD("mnet_qos_rel") };
    case "peak": return { v: rfD("mnet_qos_peak") };
    case "mean": return { v: rfD("mnet_qos_mean") };
    case "apn": return { v: rfD("mnet_pdn_apn") };
    case "ip4": return { v: rfD("mnet_pdn_ip4") };
    case "ip6": return { v: rfD("mnet_pdn_ip6") };
    case "dns1": return { v: rfD("mnet_pdn_dns1") };
    case "dns2": return { v: rfD("mnet_pdn_dns2") };
    case "mtu": return { v: rfD("mnet_pdn_mtu") ? rfD("mnet_pdn_mtu") + " B" : "" };
    case "dev": return { v: rfD("mnet_data_dev") };
    case "pdn": {
        var raw = rfD("mnet_pdn_list");
        if (!raw) return { v: "" };
        var arr = raw.split(";"), out = [], i, f;
        for (i = 0; i < arr.length; i++) {
            f = arr[i].split(":");
            if (f.length < 4) continue;
            out.push(f[0] + " " + f[1] + " (" + f[2] + ") " + (f[3] === "1" ? rfU("已激活", "active") : rfU("未激活", "inactive")));
        }
        return { v: out.join("  |  ") };
    }
    case "raw_qos":
        return { v: rfD("mnet_qos_raw"),
                 n: rfU("cid,QCI,DL,UL,DLmax,ULmax,DLgb,ULgb", "") };
    case "raw_req": return { v: rfD("mnet_qos_gprs") };
    case "raw_neg": return { v: rfD("mnet_qos_neg") };
    case "raw_cereg": return { v: rfD("mnet_cereg_raw") };
    default: return { v: rfD(key) };
    }
}

function rfRenderSkeleton() {
    var html = "", i, j, g, r, rows;
    for (i = 0; i < g_rfGroups.length; i++) {
        g = g_rfGroups[i];
        rows = rfRows(g);
        if (!rows) { continue; }
        g._rows = rows;
        html += "<div class='di-group'>";
        html += "<div class='di-title'>" + (g.t[rfEn() ? "en_us" : "zh_cn"]) + "</div>";
        html += "<div class='layui-table di-table' lay-skin='nob'>";
        for (j = 0; j < rows.length; j++) {
            r = rows[j];
            html += "<div class='di-row'>"
                + "<div class='di-k' id='rfk_" + r + "'>" + rfL(r) + "</div>"
                + "<div class='di-v'><span class='di-val' id='rf_" + r + "'>--</span>"
                + "<span class='di-note' id='rfn_" + r + "'></span></div>"
                + "</div>";
        }
        html += "</div></div>";
    }
    $("#rfRoot").html(html);
    g_rfRendered = true;
}

function rfUpdate() {
    var i, j, g, r, o, rows;
    for (i = 0; i < g_rfGroups.length; i++) {
        g = g_rfGroups[i];
        rows = g._rows || rfRows(g);
        if (!rows) { continue; }
        for (j = 0; j < rows.length; j++) {
            r = rows[j];
            o = rfVal(r);
            var lbl = rfLabelOf(r);
            if (!lbl) {
                $("#rf_" + r).text("--");
                $("#rfn_" + r).text("");
                $("#rfk_" + r).closest(".di-row").hide();
                continue;
            }
            $("#rfk_" + r).closest(".di-row").show();
            $("#rfk_" + r).text(lbl);
            $("#rf_" + r).text(o.v || "--");

            $("#rfn_" + r).text((rfMode() === "full") ? (o.n || "") : "");
        }
    }

}

function rfLoad() {
    $.ajax({
        url: "/do/rf", type: "GET", dataType: "json", timeout: 12000, cache: false,
        success: function (o) {
            if (o && o.retcode === 0) {
                g_rfData = o;
                if (!g_rfRendered) { rfRenderSkeleton(); }
                rfUpdate();
            } else if (!g_rfRendered) {
                rfRenderSkeleton();
                $("#rfRoot").prepend("<div style='padding:10px 2px;color:#c0392b;font-size:13px'>" +
                    (typeof str_rf_failed !== "undefined" ? str_rf_failed : "读取射频参数失败，请稍后重试") + "</div>");
            }
        },
        error: function () {
            if (!g_rfRendered) {
                rfRenderSkeleton();
                $("#rfRoot").prepend("<div style='padding:10px 2px;color:#c0392b;font-size:13px'>" +
                    (typeof str_rf_failed !== "undefined" ? str_rf_failed : "读取射频参数失败，请稍后重试") + "</div>");
            }
        }
    });
}

function initModePage() {
    var _el = document.getElementById("rfRoot");
    if (_el && _el.getAttribute("data-inited") === "1") { return; }
    if (_el) { _el.setAttribute("data-inited", "1"); }


    if (typeof v510BindModeSwitch === "function") {
        v510BindModeSwitch(function () {
            g_rfRendered = false;
            rfRenderSkeleton();
            rfUpdate();
        });
    }
    /* ★ 先把骨架画出来：之前骨架只在 AJAX 成功后画，接口一慢/一报错就整页空白 */
    if (!g_rfRendered) { rfRenderSkeleton(); }
    rfLoad();
    if (g_rfTimer) { clearInterval(g_rfTimer); }
    g_rfTimer = setInterval(function () {
        if (!$("#rfRoot").length) { clearInterval(g_rfTimer); g_rfTimer = null; return; }
        rfLoad();
    }, 3000);
}

/* 自举：settings.html 用 .html(片段) 注入，jQuery 对 <script src> 是异步 eval，
   内联的 initModePage() 可能先跑（那时本文件还没定义完）→ 页面全空。
   参考 js/cardmode.js 的做法。 */
(function () {
    var el = document.getElementById("rfRoot");
    if (!el && window.location.hash !== "#rfparamters") { return; }
    if (el && el.getAttribute("data-inited") === "1") { return; }
    if (typeof initModePage === "function") { initModePage(); }
})();
