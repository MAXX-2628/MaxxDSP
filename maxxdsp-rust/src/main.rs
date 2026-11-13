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

use dsp::{CrossoverOrder, LinkwitzRileyCrossover, PeakLimiter};
use state::DspState;

const LANDR_UI_HTML: &str = include_str!("../../tools/aux_router/web/index.html");

fn main() {
    println!("========================================================================");
    println!("        MaxxDSP Pro (Rust Engine) & Studio Control Center               ");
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
        .args(&[&edge_url, "--window-size=1180,820"])
        .spawn();

    println!("[UI] Launched MaxxDSP Studio Pro Desktop App Window.\n");

    // Rust Audio Real-Time DSP Processing Thread (48 kHz simulated loop)
    let dsp_state = Arc::clone(&state);
    thread::spawn(move || {
        let sample_rate = 48000.0f32;
        let mut crossover = LinkwitzRileyCrossover::new();
        let mut limiter_aux1 = PeakLimiter::new(sample_rate, -0.1, 1.0, 90.0);
        let mut limiter_aux2 = PeakLimiter::new(sample_rate, -0.1, 1.0, 150.0);

        let mut phase: f32 = 0.0;
        let frames = 256;

        loop {
            let fc = dsp_state.crossover_freq.load(Ordering::Relaxed);
            let slope = dsp_state.woofer_slope_order.load(Ordering::Relaxed);
            let knee_q = dsp_state.woofer_knee_q.load(Ordering::Relaxed);
            let sat_bypass = dsp_state.satellite_hp_bypass.load(Ordering::Relaxed);
            let active = dsp_state.crossover_active.load(Ordering::Relaxed);
            let woofer_gain_db = dsp_state.woofer_gain_db.load(Ordering::Relaxed);
            let woofer_gain = 10.0f32.powf(woofer_gain_db / 20.0);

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

            let mut peak_in = 0.0f32;
            let mut peak_aux1 = 0.0f32;
            let mut peak_aux2 = 0.0f32;

            for _ in 0..frames {
                // Synthesize 50 Hz sub-bass + 800 Hz high test tone
                let t = phase / sample_rate;
                let sub = 0.40 * (2.0 * PI * 50.0 * t).sin();
                let high = 0.20 * (2.0 * PI * 800.0 * t).sin();
                let sample_in = sub + high;
                phase += 1.0;
                if phase > sample_rate {
                    phase -= sample_rate;
                }

                let (mut low, high_out) = crossover.process_sample(sample_in);
                low *= woofer_gain;

                let sat_limited = limiter_aux1.process_sample(high_out);
                let woofer_limited = limiter_aux2.process_sample(low);

                peak_in = peak_in.max(sample_in.abs());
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

            thread::sleep(Duration::from_millis(5));
        }
    });

    println!("------------------------------------------------------------------------");
    println!("MaxxDSP Studio Pro (Rust) is running.");
    println!("Press Ctrl+C to terminate cleanly.");
    println!("------------------------------------------------------------------------");

    loop {
        thread::sleep(Duration::from_secs(1));
    }
}
