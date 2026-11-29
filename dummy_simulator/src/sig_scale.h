/**
 * @brief dummy_simulator: display scale of the signals of the scope (v0.1.5; adaptation of src/sig_scale.h of
 *        lock_in+pid 2.2.18 to the muxers of fpga/rtl/dummy.v)
 *
 * What one count of a signal of the FPGA is in volts, for the DISPLAY only (scope traces, Measure table, scope trigger
 * level in volts, Y range of the auto-set). The FPGA always gets the same integers: nothing here changes a register of
 * the simulator (the simulation is integers in -> integers out). Raw Mode (dummy_osc_raw_mode) does not use this:
 * everything is shown as the plain integers.
 *
 * A signal is shown as  V = (n + c) * fs / 8192,  n the integer of the FPGA, fs the voltage of 8192 counts and c a
 * correction in counts (rp_sig_scale()). Rules:
 *
 *  - in1 / in2 (OscA / OscB 2 / 3, and "Input Signal" (OscA 1) with Input = in1 / in2): full scale of that input in
 *    its range (gain_ch1 / gain_ch2 = jumper of IN1 / IN2: 0 LV, 1 HV), times the probe attenuation of that input
 *    (prb_att_ch1 / prb_att_ch2), and the ADC offset correction of that input and range (calib.h). Kind INPUT.
 *  - "Input Signal" with Input = in1+in2 / in1-in2 (the only combinations of the two inputs): the mean of the IN1 and
 *    IN2 full scales of the range in use (times the probe attenuation); IN1 and IN2 with different range or probe: the
 *    mean of the LV full scales without probe factor (approximate). c = 0. Kind MEAN.
 *  - The dedicated output signals of the simulator, "Output" (salida) and "Simulated Output" (simul), the role of
 *    ctrl_A / ctrl_B in the lock-in Apps: full scale of the DAC they go to (be_chX_fs = FS_DAC / gainCalc, 2 V chip on
 *    Gen2 boards). Routed directly by dummy_out1_sw / dummy_out2_sw (first OUT1, then OUT2): that DAC and its offset
 *    (c = -be_chX_dc_offs, official library: n = V*8192/FS + offset), the volts at the connector. Not routed: the
 *    OUT1 DAC (the bench routes the response to Out1), c = 0. Kind OUT.
 *  - Everything else, ALSO WHEN IT IS ROUTED TO OUT1 / OUT2 (Simulated Ramp, Out of LPF / HPF, Added Noise, Peak Out,
 *    Normal Noise, Drift, Baseline, "0"): the NOMINAL factory conversion, 8192 counts = 1 V, c = 0, the same on every
 *    board. Kind NOM. (Rule of the user for the lock-in Apps: routed references nominal, only ctrl_A / ctrl_B with
 *    the DAC; build 10 of 0.1.5, build 9 gave the DAC scale to any routed signal.)
 *
 * Before v0.1.5 channel A used the IN1 and channel B the IN2 full scale and ADC offset for ANY signal (e.g. the
 * Simulated Ramp x20 with Ch1 HV), with the 2013 layout of the EEPROM only (wrong on Gen2 boards).
 *
 * Header only (static inline): used by main.c (scale_ch1/2) and worker.c (traces, Measure, trigger, auto-set), and by
 * the host test test/sig_scale_test.c.
 */
#ifndef __SIG_SCALE_H
#define __SIG_SCALE_H

#include <stdint.h>
#include "calib.h"

/* signals (not FPGA codes: the selectors map their codes to these) */
enum {
    RP_SIG_ZERO = 0, RP_SIG_IN1, RP_SIG_IN2, RP_SIG_IN_SUM, RP_SIG_IN_DIFF,
    RP_SIG_SIGNAL_IN,                /* "Input Signal": in1 / in2 / in1+in2 / in1-in2 by dummy_entrada */
    RP_SIG_SALIDA,                   /* "Output": the simulated peak on the Input Signal */
    RP_SIG_SIMUL,                    /* "Simulated Output": the simulated peak on the Simulated Ramp */
    RP_SIG_RAMP, RP_SIG_LPF, RP_SIG_HPF, RP_SIG_NOISE,
    RP_SIG_INT,                      /* other internal signals (Peak Out, Normal Noise, Drift, Baseline) */
    RP_SIG_N
};

/* kind of scale (rp_sig_scale()) */
#define RP_SIG_KIND_INPUT  0   /* calibration of one input (in1 / in2) */
#define RP_SIG_KIND_MEAN   1   /* mean of the IN1 / IN2 full scales (in1+in2, in1-in2), no offset */
#define RP_SIG_KIND_OUT    2   /* DAC of the output Output / Simulated Output go to */
#define RP_SIG_KIND_NOM    3   /* everything else: nominal 8192 counts = 1 V, offset 0 */

/* settings that choose the scale */
typedef struct rp_sig_sel_s {
    int gain1, gain2;          /* gain_ch1 / gain_ch2: 0 LV, 1 HV */
    int att1, att2;            /* prb_att_ch1 / prb_att_ch2: 0 x1, 1 x10 */
    int out1_sw, out2_sw;      /* dummy_out1_sw / dummy_out2_sw */
    int entrada;               /* dummy_entrada: 0 in1, 1 in2, 2 in1+in2, 3 in1-in2 */
} rp_sig_sel_t;

/* voltage of a full scale field (old units: V * 2^32 / 100) */
static inline double rp_sig_fs_v(uint32_t fs)
{
    return fs / 4294967296.0 * 100.0;
}

/* scope selectors (dummy_oscA_sw: ch 0, dummy_oscB_sw: ch 1; muxer_reg5 i_muxer5_scope1/2 of dummy.v) -> signal */
static inline int rp_sig_of_osc_sw(int ch, int sw)
{
    static const int t[] = {
        RP_SIG_RAMP /* A: ramp, B: simul (below) */, RP_SIG_SIGNAL_IN /* A: signal_in, B: salida (below) */,
        RP_SIG_IN1, RP_SIG_IN2, RP_SIG_LPF, RP_SIG_HPF, RP_SIG_INT /* val_fun (Peak Out) */, RP_SIG_SALIDA,
        RP_SIG_INT /* rand_norm */, RP_SIG_NOISE, RP_SIG_RAMP, RP_SIG_SIMUL, RP_SIG_INT /* drift */,
        RP_SIG_INT /* base */ };
    if(ch && sw == 0) return RP_SIG_SIMUL;
    if(ch && sw == 1) return RP_SIG_SALIDA;
    if(sw >= 0 && sw < (int)(sizeof(t) / sizeof(t[0])))
        return t[sw];
    return RP_SIG_ZERO;   /* 14..31: 0 */
}

/* output selectors (dummy_out1_sw / dummy_out2_sw; muxer4 out1_sw_m / out2_sw_m of dummy.v) -> signal of the DAC */
static inline int rp_sig_of_out_sw(int sw)
{
    static const int t[] = { RP_SIG_ZERO, RP_SIG_SALIDA, RP_SIG_IN1, RP_SIG_IN2, RP_SIG_LPF, RP_SIG_HPF, RP_SIG_NOISE,
                             RP_SIG_RAMP, RP_SIG_SIMUL };
    if(sw >= 0 && sw < (int)(sizeof(t) / sizeof(t[0])))
        return t[sw];
    return RP_SIG_ZERO;   /* 9..15: 0 */
}

/* Input selector (dummy_entrada; muxer_reg3 i_muxer3_signal_in) -> signal */
static inline int rp_sig_of_entrada(int e)
{
    switch(e) {
    case 0:  return RP_SIG_IN1;
    case 1:  return RP_SIG_IN2;
    case 2:  return RP_SIG_IN_SUM;
    case 3:  return RP_SIG_IN_DIFF;
    default: return RP_SIG_ZERO;
    }
}

/* full scale [V] of input 1 / 2 in LV (hv = 0) or HV */
static inline double rp_sig_in_fs(const rp_calib_params_t *c, int input, int hv)
{
    if(input == 1)
        return rp_sig_fs_v(hv ? c->fe_ch1_fs_g_lo : c->fe_ch1_fs_g_hi);
    return rp_sig_fs_v(hv ? c->fe_ch2_fs_g_lo : c->fe_ch2_fs_g_hi);
}

/* mean input full scale (in1+in2, in1-in2, see the top) */
static inline double rp_sig_in_common_fs(const rp_calib_params_t *c, const rp_sig_sel_t *s)
{
    int hv1 = (s->gain1 != 0), hv2 = (s->gain2 != 0), a1 = (s->att1 > 0), a2 = (s->att2 > 0);
    if(hv1 == hv2 && a1 == a2)
        return (rp_sig_in_fs(c, 1, hv1) + rp_sig_in_fs(c, 2, hv1)) / 2.0 * (a1 ? 10.0 : 1.0);
    return (rp_sig_in_fs(c, 1, 0) + rp_sig_in_fs(c, 2, 0)) / 2.0;
}

/* scale of a signal: *fs_v voltage of 8192 counts, *offs correction in counts (V = (n + offs) * fs_v / 8192),
 * returns the kind (RP_SIG_KIND_*) */
static inline int rp_sig_scale(const rp_calib_params_t *c, const rp_sig_sel_t *s, int sig, double *fs_v, int32_t *offs)
{
    int d;
    if(sig == RP_SIG_SIGNAL_IN)
        sig = rp_sig_of_entrada(s->entrada);

    if(sig == RP_SIG_IN1 || sig == RP_SIG_IN2) {
        int in = (sig == RP_SIG_IN1) ? 1 : 2;
        int hv = ((in == 1 ? s->gain1 : s->gain2) != 0);
        int att = ((in == 1 ? s->att1 : s->att2) > 0);
        *fs_v = rp_sig_in_fs(c, in, hv) * (att ? 10.0 : 1.0);
        *offs = rp_calib_adc_offs(c, in, hv);
        return RP_SIG_KIND_INPUT;
    }
    if(sig == RP_SIG_IN_SUM || sig == RP_SIG_IN_DIFF) {
        *fs_v = rp_sig_in_common_fs(c, s);
        *offs = 0;
        return RP_SIG_KIND_MEAN;
    }
    if(sig == RP_SIG_SALIDA || sig == RP_SIG_SIMUL) {
        const int direct[2] = { rp_sig_of_out_sw(s->out1_sw), rp_sig_of_out_sw(s->out2_sw) };
        for(d = 0; d < 2; d++) {
            if(direct[d] == sig) {     /* routed: the integer of that DAC, its full scale and offset */
                *fs_v = rp_sig_fs_v(d ? c->be_ch2_fs : c->be_ch1_fs);
                *offs = -(d ? c->be_ch2_dc_offs : c->be_ch1_dc_offs);
                return RP_SIG_KIND_OUT;
            }
        }
        *fs_v = rp_sig_fs_v(c->be_ch1_fs);   /* not routed: OUT1 DAC, no offset */
        *offs = 0;
        return RP_SIG_KIND_OUT;
    }
    *fs_v = 1.0;    /* everything else: nominal 8192 counts = 1 V */
    *offs = 0;
    return RP_SIG_KIND_NOM;
}

#ifdef DUMMY_OSCA_SW
/* settings of a parameter table of the controller (main.h) */
static inline void rp_sig_sel_of_params(rp_sig_sel_t *s, const rp_app_params_t *p)
{
    s->gain1   = (int)p[GAIN_CH1].value;
    s->gain2   = (int)p[GAIN_CH2].value;
    s->att1    = (int)p[PRB_ATT_CH1].value;
    s->att2    = (int)p[PRB_ATT_CH2].value;
    s->out1_sw = (int)p[DUMMY_OUT1_SW].value;
    s->out2_sw = (int)p[DUMMY_OUT2_SW].value;
    s->entrada = (int)p[DUMMY_ENTRADA].value;
}

/* scale of the signal shown on scope channel A (ch 0) or B (ch 1) */
static inline int rp_sig_osc_scale(const rp_calib_params_t *c, const rp_app_params_t *p, int ch,
                                   float *fs_v, int32_t *offs)
{
    rp_sig_sel_t s;
    double fs = 1;
    int32_t o = 0;
    int k;
    rp_sig_sel_of_params(&s, p);
    k = rp_sig_scale(c, &s, rp_sig_of_osc_sw(ch, (int)p[ch ? DUMMY_OSCB_SW : DUMMY_OSCA_SW].value), &fs, &o);
    if(fs_v) *fs_v = (float)fs;
    if(offs) *offs = o;
    return k;
}
#endif

#endif /* __SIG_SCALE_H */
