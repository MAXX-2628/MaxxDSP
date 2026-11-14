use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU8, Ordering};

pub struct AtomicF32 {
    bits: AtomicI32,
}

impl AtomicF32 {
    pub const fn new(val: f32) -> Self {
        Self {
            bits: AtomicI32::new(val.to_bits() as i32),
        }
    }

    #[inline]
    pub fn load(&self, order: Ordering) -> f32 {
        f32::from_bits(self.bits.load(order) as u32)
    }

    #[inline]
    pub fn store(&self, val: f32, order: Ordering) {
        self.bits.store(val.to_bits() as i32, order);
    }
}

pub struct DspState {
    pub crossover_freq: AtomicF32,
    pub satellite_hp_bypass: AtomicBool,
    pub crossover_active: AtomicBool,
    pub routing_mode: AtomicU8,
    pub woofer_gain_db: AtomicF32,
    pub aux1_gain_db: AtomicF32,
    pub aux1_bass_db: AtomicF32,
    pub aux1_treble_db: AtomicF32,
    pub master_gain_db: AtomicF32,
    pub aux1_muted: AtomicBool,
    pub aux2_muted: AtomicBool,
    pub aux1_sample_rate: AtomicI32,
    pub aux2_sample_rate: AtomicI32,
    pub anti_rumble_active: AtomicBool,
    pub anti_rumble_freq: AtomicF32,
    pub phase_invert: AtomicBool,
    pub use_test_tone: AtomicBool,
    pub woofer_slope_order: AtomicI32,
    pub woofer_knee_q: AtomicF32,
    pub woofer_curve_profile: AtomicI32,
    pub woofer_eq_gain_db: AtomicF32,
    pub woofer_eq_freq: AtomicF32,
    pub woofer_eq_q: AtomicF32,

    // --- Modern Git-Inspired DSP Extensions ---
    // 10-Band Parametric Equalizer
    pub eq_enabled: AtomicBool,
    pub eq_bands: [AtomicF32; 10],

    // Psychoacoustic Dynamic Bass Enhancer (MaxxBass style)
    pub dynamic_bass_enabled: AtomicBool,
    pub dynamic_bass_intensity: AtomicF32,
    pub dynamic_bass_freq: AtomicF32,

    // Studio Dynamics Compressor & Limiter
    pub comp_enabled: AtomicBool,
    pub comp_threshold_db: AtomicF32,
    pub comp_ratio: AtomicF32,
    pub comp_attack_ms: AtomicF32,
    pub comp_release_ms: AtomicF32,
    pub comp_makeup_gain_db: AtomicF32,
    pub meter_comp_gr: AtomicF32,

    // Acoustic Room Convolver / IR Engine
    pub convolver_enabled: AtomicBool,
    pub convolver_profile: AtomicI32,
    pub convolver_wet_dry: AtomicF32,

    // Real-Time Telemetry Meters
    pub meter_in: AtomicF32,
    pub meter_aux1: AtomicF32,
    pub meter_aux2: AtomicF32,
}

impl Default for DspState {
    fn default() -> Self {
        Self {
            crossover_freq: AtomicF32::new(100.0),
            satellite_hp_bypass: AtomicBool::new(true),
            crossover_active: AtomicBool::new(true),
            routing_mode: AtomicU8::new(0),
            woofer_gain_db: AtomicF32::new(6.0),
            aux1_gain_db: AtomicF32::new(0.0),
            aux1_bass_db: AtomicF32::new(0.0),
            aux1_treble_db: AtomicF32::new(0.0),
            master_gain_db: AtomicF32::new(0.0),
            aux1_muted: AtomicBool::new(false),
            aux2_muted: AtomicBool::new(false),
            aux1_sample_rate: AtomicI32::new(192000), // Realtek default
            aux2_sample_rate: AtomicI32::new(48000),
            anti_rumble_active: AtomicBool::new(true),
            anti_rumble_freq: AtomicF32::new(30.0),
            phase_invert: AtomicBool::new(false),
            use_test_tone: AtomicBool::new(false),
            woofer_slope_order: AtomicI32::new(4), // 24 dB/oct
            woofer_knee_q: AtomicF32::new(0.7071),
            woofer_curve_profile: AtomicI32::new(1), // Harman Cinema Tilt
            woofer_eq_gain_db: AtomicF32::new(6.0),
            woofer_eq_freq: AtomicF32::new(75.0),
            woofer_eq_q: AtomicF32::new(0.7071),

            // 10-Band EQ Defaults (Flat 0.0 dB)
            eq_enabled: AtomicBool::new(true),
            eq_bands: [
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
                AtomicF32::new(0.0),
            ],

            // Dynamic Bass Enhancer Defaults
            dynamic_bass_enabled: AtomicBool::new(true),
            dynamic_bass_intensity: AtomicF32::new(0.45),
            dynamic_bass_freq: AtomicF32::new(75.0),

            // Studio Compressor Defaults
            comp_enabled: AtomicBool::new(true),
            comp_threshold_db: AtomicF32::new(-16.0),
            comp_ratio: AtomicF32::new(3.0),
            comp_attack_ms: AtomicF32::new(12.0),
            comp_release_ms: AtomicF32::new(140.0),
            comp_makeup_gain_db: AtomicF32::new(2.5),
            meter_comp_gr: AtomicF32::new(0.0),

            // Convolver Defaults
            convolver_enabled: AtomicBool::new(false),
            convolver_profile: AtomicI32::new(0),
            convolver_wet_dry: AtomicF32::new(0.20),

            // Meters
            meter_in: AtomicF32::new(-60.0),
            meter_aux1: AtomicF32::new(-60.0),
            meter_aux2: AtomicF32::new(-60.0),
        }
    }
}
