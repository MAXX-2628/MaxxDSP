#![allow(dead_code, unused_imports)]

mod audio;
mod dsp;
mod server;
mod state;

use std::f32::consts::PI;
use std::process::Command;
use std::sync::atomic::Ordering;
use std::sync::Arc;
use std::thread;
use std::time::Duration;

use dsp::{
    BiquadCoefficients, BiquadFilter, Convolver, CrossoverOrder, DynamicBass, DynamicsCompressor,
    FilterType, LinkwitzRileyCrossover, ParametricEq, PeakLimiter, NUM_EQ_BANDS,
};
use state::DspState;

const LANDR_UI_HTML: &str = include_str!("../../tools/aux_router/web/index.html");

fn main() {
    println!("========================================================================");
    println!("   MaxxDSP Rust Simulator / UI demo (generated test signal, no audio devices)");
    println!("========================================================================\n");

    let state = Arc::new(DspState::default());
    let port = 8080;

    // Start Rust embedded HTTP Server
    if let Err(e) = server::start_http_server(port, Arc::clone(&state), LANDR_UI_HTML) {
        eprintln!("[ERROR] Failed to start HTTP server on port {}: {}", port, e);
        return;
    }

    println!("[OK] MaxxDSP Rust Audio Core & Web API active on http://localhost:{}/", port);

    // Auto-launch LANDR Pro Studio Desktop Window via Edge App Mode
    let edge_url = format!("--app=http://localhost:{}/", port);
    let _ = Command::new("msedge.exe")
        .args(&[&edge_url, "--window-size=1200,860"])
        .spawn();

    println!("[UI] Launched MaxxDSP Studio Pro Desktop App Window.\n");

    // Rust Audio Real-Time DSP Processing Thread (48 kHz master DSP chain)
    let dsp_state = Arc::clone(&state);
    thread::spawn(move || {
        let sample_rate = 48000.0f32;

        let mut parametric_eq = ParametricEq::new(sample_rate);
        let mut dynamic_bass = DynamicBass::new(sample_rate);
        let mut convolver = Convolver::new(sample_rate);
        let mut crossover = LinkwitzRileyCrossover::new();
        let mut compressor = DynamicsCompressor::new(sample_rate);
        let mut limiter_aux1 = PeakLimiter::new(sample_rate, -0.1, 1.0, 90.0);
        let mut limiter_aux2 = PeakLimiter::new(sample_rate, -0.1, 1.0, 150.0);
        let mut aux1_bass_filter = BiquadFilter::new();
        let mut aux1_treble_filter = BiquadFilter::new();
        let mut prev_aux1_bass = 0.0f32;
        let mut prev_aux1_treble = 0.0f32;

        let mut phase: f32 = 0.0;
        let frames = 256;

        loop {
            // 1. Sync 10-Band EQ parameters
            let eq_on = dsp_state.eq_enabled.load(Ordering::Relaxed);
            parametric_eq.enabled = eq_on;
            for i in 0..NUM_EQ_BANDS {
                let g = dsp_state.eq_bands[i].load(Ordering::Relaxed);
                if (parametric_eq.bands[i].gain_db - g).abs() > 0.05 {
                    parametric_eq.set_band_gain(i, g);
                }
            }

            // 2. Sync Dynamic Bass parameters
            let dyn_bass_on = dsp_state.dynamic_bass_enabled.load(Ordering::Relaxed);
            let dyn_bass_int = dsp_state.dynamic_bass_intensity.load(Ordering::Relaxed);
            let dyn_bass_freq = dsp_state.dynamic_bass_freq.load(Ordering::Relaxed);
            dynamic_bass.enabled = dyn_bass_on;
            dynamic_bass.intensity = dyn_bass_int;
            if (dynamic_bass.frequency - dyn_bass_freq).abs() > 0.5 {
                dynamic_bass.set_parameters(dyn_bass_freq, dyn_bass_int);
            }

            // 3. Sync Convolver parameters
            let conv_on = dsp_state.convolver_enabled.load(Ordering::Relaxed);
            let conv_prof = dsp_state.convolver_profile.load(Ordering::Relaxed) as usize;
            let conv_mix = dsp_state.convolver_wet_dry.load(Ordering::Relaxed);
            convolver.enabled = conv_on;
            convolver.wet_dry = conv_mix;
            if convolver.ir_profile != conv_prof {
                convolver.set_profile(conv_prof);
            }

            // 4. Sync Crossover parameters
            let fc = dsp_state.crossover_freq.load(Ordering::Relaxed);
            let slope = dsp_state.woofer_slope_order.load(Ordering::Relaxed);
            let knee_q = dsp_state.woofer_knee_q.load(Ordering::Relaxed);
            let sat_bypass = dsp_state.satellite_hp_bypass.load(Ordering::Relaxed);
            let active = dsp_state.crossover_active.load(Ordering::Relaxed);
            let master_gain_db = dsp_state.master_gain_db.load(Ordering::Relaxed);
            let master_gain = 10.0f32.powf(master_gain_db / 20.0);

            let aux1_gain_db = dsp_state.aux1_gain_db.load(Ordering::Relaxed);
            let sat_gain = if dsp_state.aux1_muted.load(Ordering::Relaxed) {
                0.0
            } else {
                10.0f32.powf(aux1_gain_db / 20.0) * master_gain
            };

            let woofer_gain_db = dsp_state.woofer_gain_db.load(Ordering::Relaxed);
            let woofer_gain = if dsp_state.aux2_muted.load(Ordering::Relaxed) {
                0.0
            } else {
                10.0f32.powf(woofer_gain_db / 20.0) * master_gain
            };

            let order = match slope {
                2 => CrossoverOrder::SecondOrder,
                8 => CrossoverOrder::EighthOrder,
                _ => CrossoverOrder::FourthOrder,
            };

            crossover.configure(
                sample_rate,
                fc,
                fc,
                order,
                knee_q,
                !active,
                sat_bypass || !active,
            );

            // 5. Sync Compressor parameters
            let comp_on = dsp_state.comp_enabled.load(Ordering::Relaxed);
            let comp_thresh = dsp_state.comp_threshold_db.load(Ordering::Relaxed);
            let comp_ratio = dsp_state.comp_ratio.load(Ordering::Relaxed);
            let comp_att = dsp_state.comp_attack_ms.load(Ordering::Relaxed);
            let comp_rel = dsp_state.comp_release_ms.load(Ordering::Relaxed);
            let comp_makeup = dsp_state.comp_makeup_gain_db.load(Ordering::Relaxed);
            compressor.enabled = comp_on;
            compressor.set_parameters(comp_thresh, comp_ratio, comp_att, comp_rel, 6.0, comp_makeup);

            // 6. Sync AUX 1 Bass and Treble Tone Filters
            let aux1_bass_db = dsp_state.aux1_bass_db.load(Ordering::Relaxed);
            let aux1_treble_db = dsp_state.aux1_treble_db.load(Ordering::Relaxed);

            if (aux1_bass_db - prev_aux1_bass).abs() > 0.05 {
                prev_aux1_bass = aux1_bass_db;
                if aux1_bass_db.abs() > 0.05 {
                    aux1_bass_filter.set_coefficients(BiquadCoefficients::make_filter(
                        FilterType::LowShelf, sample_rate, 100.0, 0.7071, aux1_bass_db,
                    ));
                } else {
                    aux1_bass_filter.set_coefficients(BiquadCoefficients::default());
                }
            }

            if (aux1_treble_db - prev_aux1_treble).abs() > 0.05 {
                prev_aux1_treble = aux1_treble_db;
                if aux1_treble_db.abs() > 0.05 {
                    aux1_treble_filter.set_coefficients(BiquadCoefficients::make_filter(
                        FilterType::HighShelf, sample_rate, 8000.0, 0.7071, aux1_treble_db,
                    ));
                } else {
                    aux1_treble_filter.set_coefficients(BiquadCoefficients::default());
                }
            }

            let mut peak_in = 0.0f32;
            let mut peak_aux1 = 0.0f32;
            let mut peak_aux2 = 0.0f32;
            let mut max_gr_db = 0.0f32;

            for _ in 0..frames {
                // Generate simulated multi-frequency audio (deep 45Hz sub, 120Hz bass punch, 1kHz vocals, 8kHz cymbal)
                let t = phase / sample_rate;
                let sub = 0.35 * (2.0 * PI * 45.0 * t).sin();
                let punch = 0.25 * (2.0 * PI * 120.0 * t).sin();
                let mid = 0.20 * (2.0 * PI * 1000.0 * t).sin();
                let high = 0.15 * (2.0 * PI * 8000.0 * t).sin();
                let sample_raw = sub + punch + mid + high;

                phase += 1.0;
                if phase > sample_rate {
                    phase -= sample_rate;
                }

                // Stage 1: 10-Band Parametric Equalizer
                let sample_eq = parametric_eq.process_sample(sample_raw);

                // Stage 2: Dynamic Psychoacoustic Bass Enhancer
                let sample_bass = dynamic_bass.process_sample(sample_eq);

                // Stage 3: Acoustic Room Convolver
                let sample_conv = convolver.process_sample(sample_bass);

                // Stage 4: Linkwitz-Riley Crossover (Splits Satellite highs and Woofer bass)
                let (mut low, mut high_out) = crossover.process_sample(sample_conv);
                high_out *= sat_gain;
                // AUX 1 Full-Range Tone Shaping (Bass & Treble)
                high_out = aux1_bass_filter.process_sample(high_out);
                high_out = aux1_treble_filter.process_sample(high_out);
                low *= woofer_gain;

                // Stage 5: Studio Dynamics Compressor
                let (comp_sat, _) = compressor.process_sample(high_out);
                let (comp_woofer, gr_db) = compressor.process_sample(low);
                max_gr_db = max_gr_db.min(gr_db);

                // Stage 6: True-Peak Brickwall Limiter + Soft Saturation
                let sat_limited = limiter_aux1.process_sample(comp_sat);
                let woofer_limited = limiter_aux2.process_sample(comp_woofer);

                peak_in = peak_in.max(sample_raw.abs());
                peak_aux1 = peak_aux1.max(sat_limited.abs());
                peak_aux2 = peak_aux2.max(woofer_limited.abs());
            }

            let to_db = |val: f32| -> f32 {
                if val <= 1.0e-5 {
                    -60.0
                } else {
                    (20.0 * val.log10()).clamp(-60.0, 6.0)
                }
            };

            dsp_state.meter_in.store(to_db(peak_in), Ordering::Relaxed);
            dsp_state.meter_aux1.store(to_db(peak_aux1), Ordering::Relaxed);
            dsp_state.meter_aux2.store(to_db(peak_aux2), Ordering::Relaxed);
            dsp_state.meter_comp_gr.store(max_gr_db, Ordering::Relaxed);

            thread::sleep(Duration::from_millis(5));
        }
    });

    println!("------------------------------------------------------------------------");
    println!("MaxxDSP Rust Simulator / UI demo is active (generated test signal, no audio devices).");
    println!("For real audio use the C++ engine: maxxdsp_aux_router.");
    println!("Pipeline: 10-Band EQ -> Dynamic Bass -> Convolver -> Crossover -> Comp -> Limiter");
    println!("Press Ctrl+C to terminate cleanly.");
    println!("------------------------------------------------------------------------");

    loop {
        thread::sleep(Duration::from_secs(1));
    }
}
