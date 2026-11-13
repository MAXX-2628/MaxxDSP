use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU8, Ordering};

pub struct AtomicF32 {
    bits: AtomicI32,
}

impl AtomicF32 {
    pub fn new(val: f32) -> Self {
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
    pub aux2_muted: AtomicBool,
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
    pub meter_in: AtomicF32,
    pub meter_aux1: AtomicF32,
    pub meter_aux2: AtomicF32,
}

impl Default for DspState {
    fn default() -> Self {
        Self {
            crossover_freq: AtomicF32::new(100.0),
            satellite_hp_bypass: AtomicBool::new(false),
            crossover_active: AtomicBool::new(true),
            routing_mode: AtomicU8::new(0),
            woofer_gain_db: AtomicF32::new(6.0),
            aux1_gain_db: AtomicF32::new(0.0),
            aux2_muted: AtomicBool::new(false),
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
            meter_in: AtomicF32::new(-60.0),
            meter_aux1: AtomicF32::new(-60.0),
            meter_aux2: AtomicF32::new(-60.0),
        }
    }
}
