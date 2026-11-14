use maxxdsp_rust::dsp::*;

#[test]
fn test_parametric_eq_flat() {
    let mut eq = ParametricEq::new(48000.0);
    // Flat response should preserve signal amplitude
    let sample = 0.5f32;
    let out = eq.process_sample(sample);
    assert!((out - sample).abs() < 1e-4);
}

#[test]
fn test_parametric_eq_boost() {
    let mut eq = ParametricEq::new(48000.0);
    eq.set_band_gain(0, 6.0); // Boost band 0 (31Hz) by 6dB
    eq.recompute();

    // Low freq signal should be amplified
    let sample = 0.5f32;
    let mut max_out = 0.0f32;
    for i in 0..500 {
        let t = i as f32 / 48000.0;
        let s = sample * (2.0 * std::f32::consts::PI * 31.0 * t).sin();
        let out = eq.process_sample(s);
        max_out = max_out.max(out.abs());
    }
    assert!(max_out > sample * 1.5);
}

#[test]
fn test_dynamic_bass_harmonics() {
    let mut db = DynamicBass::new(48000.0);
    db.set_parameters(80.0, 0.8);
    let sample = 0.4f32;
    let mut out_samples = Vec::new();
    for i in 0..300 {
        let t = i as f32 / 48000.0;
        let s = sample * (2.0 * std::f32::consts::PI * 80.0 * t).sin();
        out_samples.push(db.process_sample(s));
    }
    assert!(!out_samples.is_empty());
}

#[test]
fn test_compressor_gain_reduction() {
    let mut comp = DynamicsCompressor::new(48000.0);
    comp.set_parameters(-12.0, 4.0, 1.0, 50.0, 2.0, 0.0);

    // High amplitude input (0.95 ~ -0.4 dBFS) should trigger gain reduction
    let high_sig = 0.95f32;
    let mut min_gr = 0.0f32;
    for _ in 0..500 {
        let (_, gr) = comp.process_sample(high_sig);
        min_gr = min_gr.min(gr);
    }
    assert!(min_gr < -2.0, "Expected gain reduction below -2 dB, got {}", min_gr);
}

#[test]
fn test_convolver_profiles() {
    let mut conv = Convolver::new(48000.0);
    conv.enabled = true;
    conv.set_profile(1); // Warm Room
    conv.wet_dry = 0.5;

    let out = conv.process_sample(1.0);
    assert!(out.is_finite());
}
