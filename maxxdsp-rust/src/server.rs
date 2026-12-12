use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::atomic::Ordering;
use std::sync::Arc;
use std::thread;

use crate::state::DspState;

pub fn start_http_server(
    port: u16,
    state: Arc<DspState>,
    html_content: &'static str,
) -> std::io::Result<()> {
    let listener = TcpListener::bind(format!("0.0.0.0:{}", port))?;
    println!("[Rust HTTP] MaxxDSP Studio Pro listening on http://localhost:{}/", port);

    thread::spawn(move || {
        for stream in listener.incoming() {
            if let Ok(stream) = stream {
                let state_clone = Arc::clone(&state);
                thread::spawn(move || {
                    handle_client(stream, state_clone, html_content);
                });
            }
        }
    });

    Ok(())
}

fn handle_client(mut stream: TcpStream, state: Arc<DspState>, html: &'static str) {
    let mut buffer = [0u8; 8192];
    let bytes_read = match stream.read(&mut buffer) {
        Ok(n) if n > 0 => n,
        _ => return,
    };

    let req_str = String::from_utf8_lossy(&buffer[..bytes_read]);
    let first_line = req_str.lines().next().unwrap_or("");
    let mut parts = first_line.split_whitespace();
    let method = parts.next().unwrap_or("GET");
    let full_url = parts.next().unwrap_or("/");

    let (path, query) = if let Some(pos) = full_url.find('?') {
        (&full_url[..pos], &full_url[pos + 1..])
    } else {
        (full_url, "")
    };

    if method == "OPTIONS" {
        let resp = "HTTP/1.1 204 No Content\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, POST\r\nConnection: close\r\n\r\n";
        let _ = stream.write_all(resp.as_bytes());
        return;
    }

    if path == "/" || path == "/index.html" {
        let resp = format!(
            "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: {}\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n{}",
            html.len(),
            html
        );
        let _ = stream.write_all(resp.as_bytes());
        return;
    }

    if path == "/api/status" {
        let mut eq_json = String::from("[");
        for i in 0..10 {
            if i > 0 {
                eq_json.push(',');
            }
            eq_json.push_str(&format!("{:.1}", state.eq_bands[i].load(Ordering::Relaxed)));
        }
        eq_json.push(']');

        let json = format!(
            r#"{{"apiVersion":1,"engine":"rust-simulator","crossoverFreq":{},"satHpBypass":{},"crossoverActive":{},"routingMode":{},"wooferGainDb":{},"aux1GainDb":{},"aux1BassDb":{},"aux1TrebleDb":{},"masterGainDb":{},"aux1Muted":{},"aux2Muted":{},"aux1SampleRate":{},"aux2SampleRate":{},"antiRumbleActive":{},"antiRumbleFreq":{},"phaseInvert":{},"useTestTone":{},"wooferSlopeOrder":{},"wooferKneeQ":{},"wooferCurveProfile":{},"wooferEqGainDb":{},"wooferEqFreq":{},"wooferEqQ":{},"meterIn":{},"meterAux1":{},"meterAux2":{},"eqEnabled":{},"eqBands":{},"dynamicBassEnabled":{},"dynamicBassIntensity":{},"dynamicBassFreq":{},"compEnabled":{},"compThreshold":{},"compRatio":{},"compAttack":{},"compRelease":{},"compMakeup":{},"meterCompGr":{},"convolverEnabled":{},"convolverProfile":{},"convolverWetDry":{}}}"#,
            state.crossover_freq.load(Ordering::Relaxed),
            state.satellite_hp_bypass.load(Ordering::Relaxed),
            state.crossover_active.load(Ordering::Relaxed),
            state.routing_mode.load(Ordering::Relaxed),
            state.woofer_gain_db.load(Ordering::Relaxed),
            state.aux1_gain_db.load(Ordering::Relaxed),
            state.aux1_bass_db.load(Ordering::Relaxed),
            state.aux1_treble_db.load(Ordering::Relaxed),
            state.master_gain_db.load(Ordering::Relaxed),
            state.aux1_muted.load(Ordering::Relaxed),
            state.aux2_muted.load(Ordering::Relaxed),
            state.aux1_sample_rate.load(Ordering::Relaxed),
            state.aux2_sample_rate.load(Ordering::Relaxed),
            state.anti_rumble_active.load(Ordering::Relaxed),
            state.anti_rumble_freq.load(Ordering::Relaxed),
            state.phase_invert.load(Ordering::Relaxed),
            state.use_test_tone.load(Ordering::Relaxed),
            state.woofer_slope_order.load(Ordering::Relaxed),
            state.woofer_knee_q.load(Ordering::Relaxed),
            state.woofer_curve_profile.load(Ordering::Relaxed),
            state.woofer_eq_gain_db.load(Ordering::Relaxed),
            state.woofer_eq_freq.load(Ordering::Relaxed),
            state.woofer_eq_q.load(Ordering::Relaxed),
            state.meter_in.load(Ordering::Relaxed),
            state.meter_aux1.load(Ordering::Relaxed),
            state.meter_aux2.load(Ordering::Relaxed),
            state.eq_enabled.load(Ordering::Relaxed),
            eq_json,
            state.dynamic_bass_enabled.load(Ordering::Relaxed),
            state.dynamic_bass_intensity.load(Ordering::Relaxed),
            state.dynamic_bass_freq.load(Ordering::Relaxed),
            state.comp_enabled.load(Ordering::Relaxed),
            state.comp_threshold_db.load(Ordering::Relaxed),
            state.comp_ratio.load(Ordering::Relaxed),
            state.comp_attack_ms.load(Ordering::Relaxed),
            state.comp_release_ms.load(Ordering::Relaxed),
            state.comp_makeup_gain_db.load(Ordering::Relaxed),
            state.meter_comp_gr.load(Ordering::Relaxed),
            state.convolver_enabled.load(Ordering::Relaxed),
            state.convolver_profile.load(Ordering::Relaxed),
            state.convolver_wet_dry.load(Ordering::Relaxed),
        );

        let resp = format!(
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n{}",
            json.len(),
            json
        );
        let _ = stream.write_all(resp.as_bytes());
        return;
    }

    if path == "/api/devices" {
        let json = r#"{"ingest":"MaxxDSP Virtual Audio Device","aux1Idx":1,"aux2Idx":2,"devices":[{"idx":1,"name":"Realtek HD Audio (Speakers)","isDefault":true},{"idx":2,"name":"Subwoofer Out (AUX 2)","isDefault":false}]}"#;
        let resp = format!(
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n{}",
            json.len(),
            json
        );
        let _ = stream.write_all(resp.as_bytes());
        return;
    }

    if path == "/api/control" {
        for param in query.split('&') {
            if let Some((k, v)) = param.split_once('=') {
                match k {
                    "crossoverFreq" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.crossover_freq.store(val.clamp(30.0, 300.0), Ordering::Relaxed);
                        }
                    }
                    "wooferGainDb" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.woofer_gain_db.store(val.clamp(-40.0, 30.0), Ordering::Relaxed);
                            state.aux2_muted.store(false, Ordering::Relaxed);
                        }
                    }
                    "aux1GainDb" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.aux1_gain_db.store(val.clamp(-40.0, 12.0), Ordering::Relaxed);
                            state.aux1_muted.store(false, Ordering::Relaxed);
                        }
                    }
                    "aux1BassDb" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.aux1_bass_db.store(val.clamp(-12.0, 12.0), Ordering::Relaxed);
                        }
                    }
                    "aux1TrebleDb" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.aux1_treble_db.store(val.clamp(-12.0, 12.0), Ordering::Relaxed);
                        }
                    }
                    "masterGainDb" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.master_gain_db.store(val.clamp(-40.0, 6.0), Ordering::Relaxed);
                        }
                    }
                    "toggleAux1Mute" => {
                        let cur = state.aux1_muted.load(Ordering::Relaxed);
                        state.aux1_muted.store(!cur, Ordering::Relaxed);
                    }
                    "toggleAux2Mute" | "toggleWooferMute" => {
                        let cur = state.aux2_muted.load(Ordering::Relaxed);
                        state.aux2_muted.store(!cur, Ordering::Relaxed);
                    }
                    "soloAux1" => {
                        state.aux1_muted.store(false, Ordering::Relaxed);
                        state.aux2_muted.store(true, Ordering::Relaxed);
                    }
                    "soloAux2" => {
                        state.aux1_muted.store(true, Ordering::Relaxed);
                        state.aux2_muted.store(false, Ordering::Relaxed);
                    }
                    "unmuteAll" => {
                        state.aux1_muted.store(false, Ordering::Relaxed);
                        state.aux2_muted.store(false, Ordering::Relaxed);
                    }
                    "wooferSlope" => {
                        if let Ok(val) = v.parse::<i32>() {
                            state.woofer_slope_order.store(val, Ordering::Relaxed);
                        }
                    }
                    "wooferKneeQ" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.woofer_knee_q.store(val.clamp(0.3, 2.5), Ordering::Relaxed);
                        }
                    }
                    "wooferProfile" => {
                        if let Ok(val) = v.parse::<i32>() {
                            state.woofer_curve_profile.store(val, Ordering::Relaxed);
                            if val == 0 {
                                state.woofer_eq_gain_db.store(0.0, Ordering::Relaxed);
                            } else if val == 1 {
                                state.woofer_eq_gain_db.store(6.0, Ordering::Relaxed);
                                state.woofer_eq_freq.store(75.0, Ordering::Relaxed);
                                state.woofer_eq_q.store(0.7071, Ordering::Relaxed);
                            } else if val == 2 {
                                state.woofer_eq_gain_db.store(8.0, Ordering::Relaxed);
                                state.woofer_eq_freq.store(60.0, Ordering::Relaxed);
                                state.woofer_eq_q.store(1.2, Ordering::Relaxed);
                            } else if val == 3 {
                                state.woofer_eq_gain_db.store(9.0, Ordering::Relaxed);
                                state.woofer_eq_freq.store(42.0, Ordering::Relaxed);
                                state.woofer_eq_q.store(1.0, Ordering::Relaxed);
                            }
                        }
                    }
                    "wooferEqGain" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.woofer_eq_gain_db.store(val, Ordering::Relaxed);
                        }
                    }
                    "wooferEqFreq" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.woofer_eq_freq.store(val, Ordering::Relaxed);
                        }
                    }
                    "wooferEqQ" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.woofer_eq_q.store(val, Ordering::Relaxed);
                        }
                    }
                    "routingMode" => {
                        if let Ok(val) = v.parse::<u8>() {
                            state.routing_mode.store(val.clamp(0, 4), Ordering::Relaxed);
                        }
                    }
                    "toggleSatHp" => {
                        let cur = state.satellite_hp_bypass.load(Ordering::Relaxed);
                        state.satellite_hp_bypass.store(!cur, Ordering::Relaxed);
                    }
                    "togglePhase" => {
                        let cur = state.phase_invert.load(Ordering::Relaxed);
                        state.phase_invert.store(!cur, Ordering::Relaxed);
                    }
                    "toggleTestTone" => {
                        let cur = state.use_test_tone.load(Ordering::Relaxed);
                        state.use_test_tone.store(!cur, Ordering::Relaxed);
                    }

                    // --- 10-Band EQ Controls ---
                    "toggleEq" => {
                        let cur = state.eq_enabled.load(Ordering::Relaxed);
                        state.eq_enabled.store(!cur, Ordering::Relaxed);
                    }
                    "eqBand0" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[0].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand1" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[1].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand2" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[2].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand3" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[3].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand4" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[4].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand5" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[5].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand6" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[6].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand7" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[7].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand8" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[8].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqBand9" => { if let Ok(val) = v.parse::<f32>() { state.eq_bands[9].store(val.clamp(-15.0, 15.0), Ordering::Relaxed); } }
                    "eqPreset" => {
                        let gains = match v {
                            "bass" => [5.0, 4.0, 2.5, 0.5, -1.0, 0.0, 1.0, 2.0, 2.5, 3.0],
                            "master" => [1.5, 1.0, 0.5, 0.0, 0.0, 0.5, 1.0, 1.5, 2.0, 2.5],
                            "clarity" => [-2.0, -1.0, 0.0, 0.5, 1.5, 3.0, 3.5, 2.0, 1.0, 0.5],
                            "club" => [6.0, 5.0, 3.0, 0.0, -1.5, 0.0, 1.5, 3.0, 4.0, 4.5],
                            "flat" => [0.0; 10],
                            _ => [0.0; 10],
                        };
                        for i in 0..10 {
                            state.eq_bands[i].store(gains[i], Ordering::Relaxed);
                        }
                    }

                    // --- Dynamic Bass Controls ---
                    "toggleDynamicBass" => {
                        let cur = state.dynamic_bass_enabled.load(Ordering::Relaxed);
                        state.dynamic_bass_enabled.store(!cur, Ordering::Relaxed);
                    }
                    "dynamicBassIntensity" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.dynamic_bass_intensity.store(val.clamp(0.0, 1.0), Ordering::Relaxed);
                        }
                    }
                    "dynamicBassFreq" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.dynamic_bass_freq.store(val.clamp(40.0, 160.0), Ordering::Relaxed);
                        }
                    }

                    // --- Studio Compressor Controls ---
                    "toggleComp" => {
                        let cur = state.comp_enabled.load(Ordering::Relaxed);
                        state.comp_enabled.store(!cur, Ordering::Relaxed);
                    }
                    "compThreshold" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.comp_threshold_db.store(val.clamp(-50.0, 0.0), Ordering::Relaxed);
                        }
                    }
                    "compRatio" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.comp_ratio.store(val.clamp(1.0, 20.0), Ordering::Relaxed);
                        }
                    }
                    "compAttack" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.comp_attack_ms.store(val.clamp(0.1, 200.0), Ordering::Relaxed);
                        }
                    }
                    "compRelease" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.comp_release_ms.store(val.clamp(5.0, 1500.0), Ordering::Relaxed);
                        }
                    }
                    "compMakeup" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.comp_makeup_gain_db.store(val.clamp(0.0, 24.0), Ordering::Relaxed);
                        }
                    }

                    // --- Convolver Controls ---
                    "toggleConvolver" => {
                        let cur = state.convolver_enabled.load(Ordering::Relaxed);
                        state.convolver_enabled.store(!cur, Ordering::Relaxed);
                    }
                    "convolverProfile" => {
                        if let Ok(val) = v.parse::<i32>() {
                            state.convolver_profile.store(val.clamp(0, 3), Ordering::Relaxed);
                        }
                    }
                    "convolverWetDry" => {
                        if let Ok(val) = v.parse::<f32>() {
                            state.convolver_wet_dry.store(val.clamp(0.0, 1.0), Ordering::Relaxed);
                        }
                    }

                    "reset" => {
                        state.crossover_freq.store(100.0, Ordering::Relaxed);
                        state.satellite_hp_bypass.store(true, Ordering::Relaxed);
                        state.aux1_gain_db.store(0.0, Ordering::Relaxed);
                        state.aux1_bass_db.store(0.0, Ordering::Relaxed);
                        state.aux1_treble_db.store(0.0, Ordering::Relaxed);
                        state.aux1_muted.store(false, Ordering::Relaxed);
                        state.aux2_muted.store(false, Ordering::Relaxed);
                        state.woofer_gain_db.store(6.0, Ordering::Relaxed);
                        state.woofer_slope_order.store(4, Ordering::Relaxed);
                        state.woofer_knee_q.store(0.7071, Ordering::Relaxed);
                        state.woofer_curve_profile.store(1, Ordering::Relaxed);
                        state.woofer_eq_gain_db.store(6.0, Ordering::Relaxed);
                        for i in 0..10 {
                            state.eq_bands[i].store(0.0, Ordering::Relaxed);
                        }
                        state.dynamic_bass_intensity.store(0.45, Ordering::Relaxed);
                        state.comp_threshold_db.store(-16.0, Ordering::Relaxed);
                        state.comp_ratio.store(3.0, Ordering::Relaxed);
                        state.convolver_enabled.store(false, Ordering::Relaxed);
                    }
                    _ => {}
                }
            }
        }

        let resp = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n{\"status\":\"ok\"}";
        let _ = stream.write_all(resp.as_bytes());
        return;
    }

    let resp = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    let _ = stream.write_all(resp.as_bytes());
}
