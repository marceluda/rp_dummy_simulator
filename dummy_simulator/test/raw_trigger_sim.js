#!/usr/bin/env node
// dummy_simulator 0.1.5: Raw Mode = plain integers (trigger level in ADC counts, Y axis, Measure units), calibration warning
// and format_oom() of index.html, with the real code of the page (the [RAW TRIGGER] block, format_oom(), calibWarn(),
// applyRawUnits(), the blur handler of the Level field and the click handler of the Raw Mode button, with mocked jQuery),
// plus static checks of src/main.c, src/worker.c and src/fpga.c (the same units on the controller side).
// Port of test/raw_trigger_sim.js and test/disp_labels_sim.js of lock_in+pid 2.2.18, reduced to what this page has.
//
// Usage:  node test/raw_trigger_sim.js [index.html]   (default ../index.html, sources in ../src; exit code 1 on failure)
//         With the index.html of 0.1.4 the checks fail (they do not stop the test).
'use strict';
const fs = require('fs'), vm = require('vm'), path = require('path');

const file = process.argv[2] || path.join(__dirname, '..', 'index.html');
const html = fs.readFileSync(file, 'utf8');
const js = [...html.matchAll(/<script(?![^>]*src=)[^>]*>([\s\S]*?)<\/script>/g)].map(m => m[1]).join('\n');
const srcDir = path.join(__dirname, '..', 'src');
const readSrc = n => { try { return fs.readFileSync(path.join(srcDir, n), 'utf8'); } catch(e) { return ''; } };
const mainc = readSrc('main.c'), mainh = readSrc('main.h'), workerc = readSrc('worker.c'), fpgac = readSrc('fpga.c');

function braceFrom(i) {
  let d = 0;
  for(let k = js.indexOf('{', i); k < js.length; k++) {
    if(js[k] == '{') d++;
    else if(js[k] == '}' && --d == 0) return js.slice(i, k + 1);
  }
  return '';
}
function fnSrc(name) { const i = js.indexOf('function ' + name + '('); return i < 0 ? '' : braceFrom(i); }
function blockSrc(tag) {
  const a = js.indexOf('// [' + tag + ' BEGIN]'), b = js.indexOf('// [' + tag + ' END]');
  return (a < 0 || b < 0) ? '' : js.slice(a, b);
}
function handlerAfter(marker, ev) {   // anonymous handler of .on(ev, function() {...}) after marker
  const i = js.indexOf(marker);
  if(i < 0) return '';
  const j = js.indexOf(".on('" + ev + "', function", i);
  return j < 0 ? '' : braceFrom(js.indexOf('function', j));
}

let fails = 0, n = 0;
function check(name, ok, info) {
  n++;
  if(!ok) fails++;
  console.log((ok ? 'ok   ' : 'FAIL ') + name + (info !== undefined ? '  [' + info + ']' : ''));
}
const near = (a, b, e) => Math.abs(a - b) <= (e || 1e-9);
function guard(f) { try { return f(); } catch(e) { return 'exception: ' + e.message; } }

// ---- mocked jQuery: elements with text/val/attr/toggle/next ------------------------------------------------------
const els = {};
function el(id) {
  if(!els[id]) els[id] = { id, _text: '', _val: '', _attr: {}, _shown: true, _cls: {},
                           _next: null, focus: false };
  return els[id];
}
function wrap(list) {
  const w = {
    text(t) { if(t === undefined) return list[0] ? list[0]._text : ''; list.forEach(e => e._text = String(t)); return w; },
    html(t) { return w.text(t); },
    val(t)  { if(t === undefined) return list[0] ? list[0]._val : ''; list.forEach(e => e._val = String(t)); return w; },
    attr(k, v) { list.forEach(e => e._attr[k] = v); return w; },
    toggle(on) { list.forEach(e => e._shown = !!on); return w; },
    next(sel) { return wrap(list.map(e => { if(!e._next) e._next = el(e.id + '__unit'); return e._next; })); },
    not(sel) { return wrap(list.filter(e => !(sel === ':focus' && e.focus))); },
    is(sel) { return list.length > 0 && !!list[0]._cls[sel.replace(/^\./, '')]; },
    toggleClass(c) { c.split(' ').forEach(k => list.forEach(e => e._cls[k] = !e._cls[k])); return w; },
    parent() { return w; }, addClass() { return w; }, removeClass() { return w; }, hide() { return w; },
    show() { return w; }, blur() { return w; }, length: list.length
  };
  return w;
}
const $ = function(sel) {
  if(typeof sel !== 'string') return wrap([sel]);
  return wrap(sel.split(',').map(s => el(s.trim().replace(/^#/, ''))));
};
$.extend = Object.assign;

const ctx = { console: { log() {}, info() {}, debug() {}, warn() {} }, Math, Number, isFinite, isNaN, String, $,
              parseLocalFloat: s => parseFloat(String(s).replace(',', '.')),
              floatToLocalString: v => String(v) };
vm.createContext(ctx);
const units_src = (js.match(/\n\s*var units\s*=\s*\{[^}]*\};/) || [''])[0];
vm.runInContext(units_src + '\n' + fnSrc('format_oom') + '\n' + blockSrc('RAW TRIGGER') + '\n' + fnSrc('calibWarn') +
                '\n' + fnSrc('applyRawUnits') + '\nthis.__get = function(e){return eval(e)};', ctx);
const G = e => guard(() => ctx.__get(e));

// ---- 1. trigger level units ---------------------------------------------------------------------------------------
console.log('1. [RAW TRIGGER] block');
check('1.0 block present', blockSrc('RAW TRIGGER').length > 0 && typeof G('trigRaw') === 'function');
const pv = { dummy_osc_raw_mode: 0, trig_source: 0, scale_ch1: 1.0, scale_ch2: 20.0, gui_reset_y_range: 40 };   // Ch2 HV
const pr = Object.assign({}, pv, { dummy_osc_raw_mode: 1 });
ctx.pv = pv; ctx.pr = pr;
check('1.1 volts: page = trig_level x scale of the trigger channel', near(G('trigLevelToPage(0.25, pv)'), 0.25));
ctx.pv2 = Object.assign({}, pv, { trig_source: 1 });
check('1.2 volts, source ChB (HV x20)', near(G('trigLevelToPage(0.25, pv2)'), 5.0));
check('1.3 raw: page = trig_level (counts, no scale)', G('trigLevelToPage(100, pr)') === 100);
check('1.4 raw: typed 100.4 -> 100 counts', G('pageToTrigLevel(100.4, pr, pr)') === 100);
check('1.5 raw: typed 9000 -> limited to 8191', G('pageToTrigLevel(9000, pr, pr)') === 8191);
check('1.6 raw: typed -9000 -> -8192', G('pageToTrigLevel(-9000, pr, pr)') === -8192);
check('1.7 volts: typed 5 V on ChB HV -> 0.25 normalized', near(G('pageToTrigLevel(5, pv2, pv2)'), 0.25));
check('1.8 volts: limited to +-gui_reset_y_range/2', near(G('pageToTrigLevel(50, pv2, pv2)'), 20 / 20));
check('1.9 raw: Level text whole counts (Math.round, -2.5 -> -2)', G('trigLevelText(-2.5, pr)') === -2);
ctx.plv = { dummy_osc_raw_mode: 0, trig_source: 0, scale_ch1: 1, scale_ch2: 1, gui_reset_y_range: 2 };
check('1.10 volts: Level text rounded to 5 decimals with +-1 V', G('trigLevelText(0.249999689324, plv)') === 0.25,
      G('trigLevelText(0.249999689324, plv)'));
check('1.11 raw limits -8192..8191', JSON.stringify(G('trigLevelLimits(pr, pr)')) === '[-8192,8191]');
check('1.12 volts limits from the server values (q) even with Raw Mode just switched off in p',
      JSON.stringify(G('trigLevelLimits(pv, pr)')) === '[-20,20]');
check('1.13 Y reset half: 8192 counts in Raw Mode, gui_reset_y_range/2 in volts',
      G('yResetHalf(pr)') === 8192 && G('yResetHalf(pv)') === 20);
// switch: 0.1 V normalized with a full scale of 1 V (max(scale) 20, gui_reset_y_range 40 -> max_norm 1) -> 819 counts
check('1.14 Raw Mode on: 0.1 normalized V -> 819 counts', G('trigLevelForRaw(0.1, pv, true)') === 819);
check('1.15 Raw Mode off: 819 counts -> 0.09998 V', near(G('trigLevelForRaw(819, pv, false)'), 819 / 8192));
ctx.pg = { dummy_osc_raw_mode: 0, scale_ch1: 1, scale_ch2: 1, gui_reset_y_range: 2 * 1.1466 };   // Gen2 LV 1.1466 V
check('1.16 Gen2 LV (max_norm 1.1466 V): 0.5 normalized V -> 3572 counts', G('trigLevelForRaw(0.5, pg, true)') === 3572,
      G('trigLevelForRaw(0.5, pg, true)'));

// ---- 2. units of the page ----------------------------------------------------------------------------------------
console.log('2. units in Raw Mode (Measure int / intpp, Level counts, Y title)');
guard(() => ctx.applyRawUnits(true));
check('2.1 Measure min/max/avg -> int', el('info_ch1_min__unit')._text === 'int' && el('info_ch2_avg__unit')._text === 'int');
check('2.2 Measure amp -> intpp', el('info_ch1_amp__unit')._text === 'intpp' && el('info_ch2_amp__unit')._text === 'intpp');
check('2.3 Level units -> counts', el('trig_lev_units')._text === 'counts');
check('2.4 Y title -> [ int ]', /int/.test(el('ytitle')._text));
guard(() => ctx.applyRawUnits(false));
check('2.5 back to V / Vpp / V', el('info_ch1_min__unit')._text === 'V' && el('info_ch1_amp__unit')._text === 'Vpp' &&
      el('trig_lev_units')._text === 'V' && el('ytitle')._text === 'Voltage [ V ]');

// ---- 3. calibration warning ---------------------------------------------------------------------------------------
console.log('3. calibWarn() / title');
guard(() => ctx.calibWarn(0));
check('3.1 user zone: no warning', el('calib_warn')._shown === false && el('calib_warn')._text === '');
guard(() => ctx.calibWarn(1));
check('3.2 factory zone: warning', el('calib_warn')._shown === true && /factory/.test(el('calib_warn')._text));
guard(() => ctx.calibWarn(2));
check('3.3 nominal: warning', el('calib_warn')._shown === true && /nominal/.test(el('calib_warn')._text));
check('3.4 #calib_warn in the title, version 0.1.5', /id="calib_warn"/.test(html) && /dummy simulator \(v0\.1\.5\)/.test(html));
check('3.5 calib_status kept by the page (display_keep_keys; not in the config list)',
      /display_keep_keys[\s\S]{0,500}calib_status/.test(js));
check('3.6 loadParams() calls calibWarn()', /calibWarn\(orig_params\.calib_status\)/.test(fnSrc('loadParams')));

// ---- 4. format_oom (bug 11 of the lock-in Apps) -------------------------------------------------------------------
console.log('4. format_oom()');
const fo = (x, u, p) => String(guard(() => ctx.format_oom(x, u, p))).replace(/&nbsp;/g, ' ');
check('4.1 115.7 uV with pre 2 -> "116 uV" (was 1.2e+2)', fo(115.7e-6, 'V', 2) === '116 uV', fo(115.7e-6, 'V', 2));
check('4.2 999.96 with pre 4 -> next prefix', fo(999.96e-3, 'V', 4) === '1.000  V' || /^1\.000 /.test(fo(999.96e-3, 'V', 4)),
      fo(999.96e-3, 'V', 4));
check('4.3 NaN -> ---', /^---/.test(fo(NaN, 'V', 3)));
let noexp = true;
for(let e = -14; e <= 14; e++) for(let pre = 1; pre <= 6; pre++) if(/e/.test(fo(1.23456 * Math.pow(10, e), 'V', pre).split(' ')[0])) noexp = false;
check('4.4 no exponential notation from 1e-14 to 1e14', noexp);

// ---- 5. Level field and Raw Mode button (real handlers) -----------------------------------------------------------
console.log('5. handlers of the page');
const blur = handlerAfter("$('#trig_level')", 'blur');
check('5.0 blur handler of #trig_level found, uses pageToTrigLevel()', /pageToTrigLevel/.test(blur));
{
  let sent = 0;
  const c2 = { $, parseLocalFloat: ctx.parseLocalFloat, floatToLocalString: ctx.floatToLocalString, Math, Number,
               isNaN, sendParams() { sent++; }, updateTriggerSlider() {}, redrawPlot() {}, user_editing: true,
               params: { local: Object.assign({}, pr, { trig_level: 0 }), original: Object.assign({}, pr) } };
  vm.createContext(c2);
  vm.runInContext(blockSrc('RAW TRIGGER') + '\nthis.__blur = ' + blur + ';', c2);
  el('trig_level')._val = '1234.6';
  guard(() => c2.__blur.call(el('trig_level')));
  check('5.1 Raw Mode: typing 1234.6 -> trig_level 1235 counts, field 1235', c2.params.local.trig_level === 1235 &&
        el('trig_level')._val === '1235', c2.params.local.trig_level + ' / ' + el('trig_level')._val);
  c2.params.local = Object.assign({}, ctx.plv, { trig_level: 0.249999689324 });
  c2.params.original = Object.assign({}, ctx.plv);
  el('trig_level')._val = '0.25';
  guard(() => c2.__blur.call(el('trig_level')));
  check('5.2 volts: leaving the field with the text it shows keeps trig_level', c2.params.local.trig_level === 0.249999689324);
  el('trig_level')._val = '0.1';
  guard(() => c2.__blur.call(el('trig_level')));
  check('5.3 volts: typing 0.1 -> 0.1 normalized', near(c2.params.local.trig_level, 0.1), sent + ' POSTs');
}
const click = handlerAfter("var input_buttons = '#dummy_osc_raw_mode", 'click');
check('5.4 Raw Mode click converts trig_level and rescales Y', /trigLevelForRaw/.test(click) && /rawModeRescaleY/.test(click));
check('5.5 places that convert the level use [RAW TRIGGER] (no "trig_level * scale" left)',
      !/trig_level \* scale/.test(js) && !/trig_level = tlev \/ scale/.test(js), (js.match(/trig_level \* scale/g) || []).length);
check('5.6 Reset Zoom and first plot use yResetHalf()', /yResetHalf\(params\.original\)/.test(fnSrc('resetZoom')) &&
      /yResetHalf\(init_params\)/.test(fnSrc('initPlot')));
check('5.7 updateRanges(): counts in Raw Mode (no mV)', /yraw \? 'counts'/.test(fnSrc('updateRanges')) &&
      /yrange < 1 && !yraw/.test(fnSrc('updateRanges')));

// ---- 6. controller (static) ---------------------------------------------------------------------------------------
console.log('6. controller sources (static)');
check('6.1 calib_status param (read only) and CALIB_STATUS_PARAM 120, PARAMS_NUM 121',
      /"calib_status"\s*,\s*2, 0, 1,\s*0,\s*2/.test(mainc) && /CALIB_STATUS_PARAM\s+120/.test(mainh) && /PARAMS_NUM\s+121/.test(mainh));
check('6.2 rp_get_params() fills calib_status from the calibration source', /CALIB_STATUS_PARAM\]\.value = \(float\)rp_main_calib_params\.source/.test(mainc));
check('6.3 trig_level limits -8192..8191 (counts in Raw Mode)', /"trig_level", 0, 1, 0,\s+-8192,\s+\+8191/.test(mainc));
check('6.3b min_y_norm limits +-20000', /"min_y_norm", 0, 0, 0, -20000, \+20000/.test(mainc));
check('6.4 Raw Mode / scope and output switches / Input reach the worker (params_change)', /p_idx == DUMMY_OSC_RAW_MODE \|\| p_idx == DUMMY_OSCA_SW/.test(mainc));
check('6.5 Raw Mode: auto-set Y range not scaled', /DUMMY_OSC_RAW_MODE\]\.value > 0\)\s*\n\s*scale = 1;/.test(mainc));
check('6.6 worker: trigger level through rp_osc_trig_level_v() (counts in Raw Mode)',
      /rp_osc_trig_level_v\(curr_params, max_adc_norm/.test(workerc) && /osc_fpga_cnv_cnt_to_trig_v\(lev/.test(workerc));
check('6.7 worker: Measure without calibration offset in Raw Mode',
      /DUMMY_OSC_RAW_MODE\]\.value > 0\)\s*\n\s*cal_dc_offs = 0;/.test(workerc));
check('6.8 worker: correction of the signal shown (sig_scale.h) and no fe_chX_dc_offs left',
      /rp_sig_osc_scale\(rp_calib_params, p, 0, NULL, cha_offs\)/.test(workerc) && !/rp_calib_params->fe_ch[12]_dc_offs/.test(workerc));
check('6.9 worker: channel B of long acquisitions with its own offset', !/chb_in_signal\[in_idx\], ch2_max_adc_v,\s*\n\s*fe_ch1_dc_offs/.test(workerc));
check('6.10 fpga.c: osc_fpga_cnv_cnt_to_trig_v() and the 14-bit mask', /float osc_fpga_cnv_cnt_to_trig_v\(/.test(fpgac) &&
      /cnts &= \(\(1<<c_osc_fpga_adc_bits\)-1\);/.test(fpgac));
check('6.12 scale of the signal shown in worker and get_scales()', /rp_sig_osc_scale\(rp_calib_params, curr_params, 0, &ch1_max_adc_v/.test(workerc) &&
      /rp_sig_osc_scale\(&rp_main_calib_params, p, 0, &ch1_max_adc_v/.test(mainc));
check('6.13 Peak Out / Noise std labels: nominal 1/8192', /var scl = 1\/8192;/.test(js));
check('6.11 main.c reads the calibration once (no "failed, using default")', !/failed, using default/.test(mainc));

console.log((fails ? 'FAIL' : 'PASS') + ': ' + n + ' checks, ' + fails + ' failures');
process.exit(fails ? 1 : 0);
