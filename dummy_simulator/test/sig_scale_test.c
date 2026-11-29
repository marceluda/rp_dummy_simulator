/*
 * dummy_simulator 0.1.5: host test of src/sig_scale.h (display scale of the signals of the scope), with the calibration
 * of RP2 (Gen1, format 1: IN LV 1 V / HV 20 V, LV corrections +210 / -20, DAC 1.0489 V offset 0) and of the Gen2 Pro
 * v2.0 of test/calib_test.c (IN LV 1.1466 / 1.1464 V, HV 28.9 V, DAC 2.321 / 2.323 V offsets 290 / 301), set by hand.
 * Checks every scope selector code (OscA / OscB 0..31) against the muxers of fpga/rtl/dummy.v, the Input selector,
 * routing to OUT1 / OUT2 and the nominal rest.
 *
 *   gcc -Wall -Werror -Isrc -o /tmp/sig_scale_test test/sig_scale_test.c src/calib.c -lm && /tmp/sig_scale_test
 *   (from the App folder; exit code 1 on failure)
 */
#include <stdio.h>
#include <math.h>
#include "sig_scale.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if(!(cond)) { fails++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while(0)

static uint32_t fs(double v) { return (uint32_t)floor(v / 100.0 * 4294967296.0 + 0.5); }

static int osc(const rp_calib_params_t *c, const rp_sig_sel_t *s, int ch, int sw, double *k, int32_t *o)
{
    return rp_sig_scale(c, s, rp_sig_of_osc_sw(ch, sw), k, o);
}

int main(void)
{
    rp_calib_params_t rp2, g2;
    rp_sig_sel_t s = { 0, 0, 0, 0, 1, 0, 0 };   /* LV, x1, out1_sw 1 (Output), out2_sw 0, Input in1 */
    double k; int32_t o; int kind, ch, sw;

    rp_default_calib_params(&rp2);
    rp2.fe_ch1_dc_offs_lv = 210; rp2.fe_ch2_dc_offs_lv = -20;
    rp2.be_ch1_fs = rp2.be_ch2_fs = 45049672;          /* 1.0489 V */
    rp_default_calib_params(&g2);
    g2.fe_ch1_fs_g_hi = fs(1.14665); g2.fe_ch2_fs_g_hi = fs(1.14637);
    g2.fe_ch1_fs_g_lo = fs(28.9156); g2.fe_ch2_fs_g_lo = fs(28.9116);
    g2.fe_ch1_dc_offs_lv = 0; g2.fe_ch2_dc_offs_lv = 6; g2.fe_ch1_dc_offs = -1; g2.fe_ch2_dc_offs = 5;
    g2.be_ch1_fs = fs(2.3210); g2.be_ch2_fs = fs(2.3234); g2.be_ch1_dc_offs = 290; g2.be_ch2_dc_offs = 301;

    printf("1. scope selectors -> signals (dummy.v i_muxer5_scope1 / scope2)\n");
    {
        static const int a[14] = { RP_SIG_RAMP, RP_SIG_SIGNAL_IN, RP_SIG_IN1, RP_SIG_IN2, RP_SIG_LPF, RP_SIG_HPF, RP_SIG_INT,
                                   RP_SIG_SALIDA, RP_SIG_INT, RP_SIG_NOISE, RP_SIG_RAMP, RP_SIG_SIMUL, RP_SIG_INT, RP_SIG_INT };
        for(sw = 0; sw < 32; sw++) {
            int ea = sw < 14 ? a[sw] : RP_SIG_ZERO, eb = ea;
            if(sw == 0) eb = RP_SIG_SIMUL;
            if(sw == 1) eb = RP_SIG_SALIDA;
            CHECK(rp_sig_of_osc_sw(0, sw) == ea && rp_sig_of_osc_sw(1, sw) == eb, "osc sw %d", sw);
        }
        CHECK(rp_sig_of_out_sw(1) == RP_SIG_SALIDA && rp_sig_of_out_sw(7) == RP_SIG_RAMP && rp_sig_of_out_sw(8) == RP_SIG_SIMUL &&
              rp_sig_of_out_sw(0) == RP_SIG_ZERO && rp_sig_of_out_sw(9) == RP_SIG_ZERO, "out sw");
    }

    printf("2. in1 / in2 (RP2): input calibration with the ADC offset correction\n");
    kind = osc(&rp2, &s, 0, 2, &k, &o);
    CHECK(kind == RP_SIG_KIND_INPUT && fabs(k - 1.0) < 1e-6 && o == 210, "OscA in1 LV: kind %d k %g o %d", kind, k, o);
    kind = osc(&rp2, &s, 1, 3, &k, &o);
    CHECK(kind == RP_SIG_KIND_INPUT && fabs(k - 1.0) < 1e-6 && o == -20, "OscB in2 LV: k %g o %d", k, o);
    s.gain1 = 1; s.att2 = 1;
    kind = osc(&rp2, &s, 0, 2, &k, &o);
    CHECK(fabs(k - 20.0) < 1e-5 && o == 0, "in1 HV: k %g o %d", k, o);
    kind = osc(&rp2, &s, 1, 2, &k, &o);
    CHECK(fabs(k - 20.0) < 1e-5, "in1 on channel B follows gain_ch1 (HV): k %g", k);
    kind = osc(&rp2, &s, 0, 3, &k, &o);
    CHECK(fabs(k - 10.0) < 1e-5 && o == -20, "in2 with probe x10 (LV): k %g o %d", k, o);
    s.gain1 = 0; s.att2 = 0;

    printf("3. Input Signal (OscA 1) by dummy_entrada\n");
    s.entrada = 1; kind = osc(&g2, &s, 0, 1, &k, &o);
    CHECK(kind == RP_SIG_KIND_INPUT && fabs(k - 1.14637) < 1e-4 && o == 6, "Input = in2 (Gen2): k %g o %d", k, o);
    s.entrada = 3; kind = osc(&g2, &s, 0, 1, &k, &o);
    CHECK(kind == RP_SIG_KIND_MEAN && fabs(k - (1.14665 + 1.14637) / 2) < 1e-4 && o == 0, "Input = in1-in2: mean, k %g", k);
    s.entrada = 2; s.gain1 = 1; kind = osc(&g2, &s, 0, 1, &k, &o);
    CHECK(kind == RP_SIG_KIND_MEAN && fabs(k - (1.14665 + 1.14637) / 2) < 1e-4, "in1+in2 with different ranges: LV mean");
    s.gain2 = 1; kind = osc(&g2, &s, 0, 1, &k, &o);
    CHECK(fabs(k - (28.9156 + 28.9116) / 2) < 1e-3, "in1+in2 both HV: HV mean %g", k);
    s.entrada = 0; s.gain1 = s.gain2 = 0;

    printf("4. signals routed to a DAC: its full scale and offset\n");
    kind = osc(&g2, &s, 1, 1, &k, &o);   /* OscB 1 = Output, out1_sw 1 */
    CHECK(kind == RP_SIG_KIND_OUT && fabs(k - 2.3210) < 1e-4 && o == -290, "Output on OUT1 (Gen2): k %g o %d", k, o);
    kind = osc(&g2, &s, 0, 7, &k, &o);   /* OscA 7 = Output */
    CHECK(kind == RP_SIG_KIND_OUT && o == -290, "OscA Output on OUT1");
    kind = osc(&g2, &s, 1, 0, &k, &o);   /* Simulated Output, not routed */
    CHECK(kind == RP_SIG_KIND_OUT && fabs(k - 2.3210) < 1e-4 && o == 0, "Simulated Output not routed: OUT1 DAC, no offset");
    s.out2_sw = 8; kind = osc(&g2, &s, 1, 0, &k, &o);
    CHECK(kind == RP_SIG_KIND_OUT && fabs(k - 2.3234) < 1e-4 && o == -301, "Simulated Output on OUT2: k %g o %d", k, o);
    s.out1_sw = 7; kind = osc(&rp2, &s, 0, 0, &k, &o);
    CHECK(kind == RP_SIG_KIND_NOM && k == 1.0 && o == 0, "Simulated Ramp routed to OUT1: nominal (build 10), k %g", k);
    kind = osc(&g2, &s, 1, 1, &k, &o);   /* Output with out1_sw 7, out2_sw 8: not routed */
    CHECK(kind == RP_SIG_KIND_OUT && fabs(k - 2.3210) < 1e-4 && o == 0, "Output not routed: OUT1 DAC, no offset");
    for(sw = 2; sw <= 8; sw++) {          /* every non-dedicated source routed to OUT1 / OUT2: nominal */
        static const int osc_of_out[9] = { -1, -1, -1, -1, 4, 5, 9, 10, -1 };
        if(osc_of_out[sw] < 0) continue;
        s.out1_sw = sw; s.out2_sw = sw;
        kind = osc(&g2, &s, 0, osc_of_out[sw], &k, &o);
        CHECK(kind == RP_SIG_KIND_NOM && k == 1.0 && o == 0, "out_sw %d routed, shown on OscA %d: nominal", sw, osc_of_out[sw]);
    }
    s.out2_sw = 8;
    s.out1_sw = 2; kind = osc(&rp2, &s, 0, 2, &k, &o);
    CHECK(kind == RP_SIG_KIND_INPUT && o == 210, "in1 routed to OUT1 stays an input");
    s.out1_sw = 1; s.out2_sw = 1; kind = osc(&g2, &s, 1, 1, &k, &o);
    CHECK(kind == RP_SIG_KIND_OUT && o == -290, "Output on both: OUT1 first");
    s.out2_sw = 0;

    printf("5. everything else nominal (8192 counts = 1 V, offset 0)\n");
    for(ch = 0; ch < 2; ch++)
        for(sw = 0; sw < 32; sw++) {
            int sig = rp_sig_of_osc_sw(ch, sw);
            if(sig == RP_SIG_IN1 || sig == RP_SIG_IN2 || sig == RP_SIG_SIGNAL_IN || sig == RP_SIG_SALIDA ||
               sig == RP_SIG_SIMUL)
                continue;
            kind = osc(&g2, &s, ch, sw, &k, &o);
            CHECK(kind == RP_SIG_KIND_NOM && k == 1.0 && o == 0, "ch %d sw %d: kind %d k %g o %d", ch, sw, kind, k, o);
        }

    printf("%s: %d checks, %d failures\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}
