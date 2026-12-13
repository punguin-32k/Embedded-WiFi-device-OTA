var g_deviceInfo = {
        manufacturer:"",
        deviceName: "",
        softwareVersion: "",
        implVersion: "",
        modemVersion: "",
        apVersion:"",
        //deviceType:"",
        hardwareVersion: "",
        macaddr: "",
        imei: "",
        meid: "",
        serial: "",
        iccid: ""
};
var g_deviceStatus = {
    uptime:"",
    totalram:"",
    freeram:"",
    usageram:"",
    cpuusage:"",
    procs:""
};
function initPageStr(){
    $("#deviceinfoStr").text(str_system_deviceinfo);
    $("#manufacturerStr").text(str_system_manufacturer + common_colon);
    /* $("#deviceNameStr").text(str_system_devicename + common_colon); */
    $("#softwareverStr").text(str_system_softwarever + common_colon);
    $("#implverStr").text(str_system_implver + common_colon);
    if (document.getElementById("webuiverStr")) {
        $("#webuiverStr").text(
            (typeof str_system_webuiver !== "undefined" ? str_system_webuiver : "WEB UI版本") + common_colon);
    }
    /* $("#modemsoftverStr").text(str_system_modem + common_colon); */
    /* $("#apsoftverStr").text(str_system_modemEX + common_colon); */
    $("#hardwareverStr").text(str_system_hardwarever + common_colon);
    $("#imeiStr").text(str_system_imei + common_colon);
    $("#meidStr").text(str_system_meid + common_colon);
    $("#wanmacStr").text(str_system_lanmac + common_colon);
    $("#serialStr").text(str_system_serial + common_colon);
    $("#IccidStr").text(str_system_iccid + common_colon);
    /* $("#deviceStatusH1Str").text(str_device_status);
    $("#cpuStr").text(str_device_cpu + common_colon);
    $("#memoryStr").text(str_device_memory + common_colon);
    $("#deviceUptimeStr").text(str_device_uptime + common_colon); */
}
function getWebuiVersion(){
    var el = document.getElementById("webuiVer");
    if (!el) { return; }
    $.ajax({
        url: "/do/ota/status", type: "GET", dataType: "text", timeout: 8000, cache: false,
        success: function (txt) {
            var o = null;
            try { o = JSON.parse(String(txt).replace(/[\u0000-\u001f]+/g, " ")); } catch (e) { o = null; }
            var v = (o && (o.local_ver || o.ver)) ? String(o.local_ver || o.ver) : "";
            $("#webuiVer").text(v || common_unknown);
        },
        error: function () { $("#webuiVer").text(common_unknown); }
    });
}

function initModePage(){
    initPageStr();
    getDeviceInfo();
    getWebuiVersion();
    //getDeviceStatus();
    showDeviceInfo();
}

function getDeviceInfo(){
    var postdata = ["device_software_version", "device_modem_inter_version", "device_ap_version",
        "ftm_device_mac","ftm_wan_mac_0",  "device_product_name","device_imei","device_meid","device_sn",
        "device_hardware_version","device_impl_version","device_manufacturer","mnet_sim_iccid"];
    ajaxGetJsonData(postdata, function(obj,data){
            if (typeof obj.retcode === "number" && obj.retcode === g_resultSuccess) {
                g_deviceInfo.manufacturer = data.device_manufacturer;
                g_deviceInfo.deviceName = data.device_product_name;
                g_deviceInfo.softwareVersion = data.device_software_version;
                g_deviceInfo.implVersion = data.device_impl_version;
                g_deviceInfo.modemVersion = data.device_modem_inter_version;
                g_deviceInfo.apVersion = data.device_ap_version;
                //g_deviceInfo.deviceType = data.devtype;
                g_deviceInfo.hardwareVersion = data.device_hardware_version;
                if(data.ftm_device_mac && data.ftm_device_mac.length > 0){
                    g_deviceInfo.macaddr = data.ftm_device_mac;
                }else if(data.ftm_wan_mac_0 && data.ftm_wan_mac_0.length > 0){
                    g_deviceInfo.macaddr = data.ftm_wan_mac_0;
                }
                g_deviceInfo.imei = data.device_imei;
                g_deviceInfo.meid = data.device_meid;
                g_deviceInfo.serial = data.device_sn;
                g_deviceInfo.iccid = data.mnet_sim_iccid;
            }
        }, {
            async: false
        });

}
function getDeviceStatus(){
    getAjaxJsonData("/action/get_device_state", function(obj){
        if (typeof obj.retcode === "number" && obj.retcode === g_resultSuccess) {
            g_deviceStatus.uptime = obj.uptime;
            g_deviceStatus.totalram = obj.totalram;
            g_deviceStatus.freeram = obj.freeram;
            g_deviceStatus.usageram = obj.usageram;
            g_deviceStatus.cpuusage = obj.cpuusage;
            g_deviceStatus.procs = obj.procs;
        }
    }, {
        async: false
    });
    showDeviceStatus();
    devicestatusTimeout = setTimeout(getDeviceStatus,3000);
}
function showDeviceStatus(){
    $("#cpu").text(g_deviceStatus.cpuusage+"%");
    $("#cpuUsage").width(g_deviceStatus.cpuusage+"%");
    $("#memory").text(transformRam(g_deviceStatus.usageram)+"/"+transformRam(g_deviceStatus.totalram));
    var width = $('.under').width();
    $("#memoryUsage").width(g_deviceStatus.usageram/g_deviceStatus.totalram*width+"px");
    $("#memoryUsage").attr("lay-percent",parseInt(g_deviceStatus.usageram/g_deviceStatus.totalram*100)+"%");
    $("#uptime").text(transformtime(g_deviceStatus.uptime));
    $("#procs").text(g_deviceStatus.procs);
}
function transformRam(ram){
    var b,kb,mb,gb;
    b = ram;
    kb = (ram/1024).toFixed(2);
    mb = (ram/1024/1024).toFixed(2);
    gb = (ram/1024/1024/1024).toFixed(2);
    if(gb == 0 && mb == 0 && kb < 1){
        return b+"B";
    }else if(gb == 0 && mb < 1){
        return kb + "KB";
    }else if(gb < 1){
        return mb + "MB";
    }else{
        return gb + "GB";
    }
}
function showDeviceInfo(){
    if (g_deviceInfo.manufacturer && g_deviceInfo.manufacturer.length > 0) {
        $("#manufacturer").text(g_deviceInfo.manufacturer);
    } else {
        $("#manufacturer").text(common_unknown);
    }
    /* if (g_deviceInfo.deviceName && g_deviceInfo.deviceName.length > 0) {
        $("#devicename").text(g_deviceInfo.deviceName);
    } else {
        $("#devicename").text(common_unknown);
    } */
    /* 2026-11-27：回退到原厂行为 —— 只用 device_software_version，空就显示未知。
       （之前加的"空则用 device_ap_version"已撤销：IMEI/序列号同样是空，
        怀疑是开机初始化时由某个 provider 写入的，等刷完 system 再确认，
        不在前端做假值。） */
    if (g_deviceInfo.softwareVersion && g_deviceInfo.softwareVersion.length > 0) {
        $("#softver").text(g_deviceInfo.softwareVersion);
    } else {
        $("#softver").text(common_unknown);
    }
    /* 实现版本：后端 mgdb(dft 层) 没这个键时返回空，退回 unknown */
    if (g_deviceInfo.implVersion && g_deviceInfo.implVersion.length > 0) {
        $("#implver").text(g_deviceInfo.implVersion);
    } else {
        $("#implver").text(common_unknown);
    }
    /* if (g_deviceInfo.modemVersion && g_deviceInfo.modemVersion.length > 0) {
        $("#modemsoftver").text(g_deviceInfo.modemVersion);
    } else {
        $("#modemsoftver").text(common_unknown);
    } */
    /* if (g_deviceInfo.apVersion && g_deviceInfo.apVersion.length > 0) {
        $("#modemsoftverEX").text(g_deviceInfo.apVersion);
    } else {
        $("#modemsoftverEX").text(common_unknown);
    } */
    if (g_deviceInfo.imei && g_deviceInfo.imei.length > 0) {
        $("#imei").text(g_deviceInfo.imei);
    } else {
        $("#imei").text(common_unknown);
    }
    if (g_deviceInfo.hardwareVersion && g_deviceInfo.hardwareVersion.length > 0) {
        $("#hardver").text(g_deviceInfo.hardwareVersion);
    } else {
        $("#hardver").text(common_unknown);
    }
    if (g_deviceInfo.macaddr && g_deviceInfo.macaddr.length > 0) {
        $("#wanmac").text(g_deviceInfo.macaddr.toUpperCase());
    } else {
        $("#wanmac").text(common_unknown);
    }
    if(g_networkType == g_networkModeCDMA || g_networkType == g_networkModeEVDO){
        $("#meidTr").show();
        if (g_deviceInfo.meid && g_deviceInfo.meid.length > 0) {
            $("#meid").text(g_deviceInfo.meid);
        } else {
            $("#meid").text(common_unknown);
        }
    }else{
        $("#meidTr").remove();
    }
    if (g_deviceInfo.serial && g_deviceInfo.serial.length > 0) {
        $("#serial").text(g_deviceInfo.serial);
    } else {
        $("#serial").text(common_unknown);
    }
    if (g_deviceInfo.iccid && g_deviceInfo.iccid.length > 0) {
        $("#IccidValue").text(g_deviceInfo.iccid);
    } else {
        $("#IccidValue").text(common_unknown);
    }
}
