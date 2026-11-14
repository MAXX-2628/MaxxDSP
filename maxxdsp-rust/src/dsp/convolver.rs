pub const IR_MAX_TAPS: usize = 256;

#[derive(Debug, Clone)]
pub struct Convolver {
    pub enabled: bool,
    pub wet_dry: f32, // 0.0 = 100% dry, 1.0 = 100% wet
    pub ir_profile: usize,
    pub sample_rate: f32,

    taps: [f32; IR_MAX_TAPS],
    tap_count: usize,

    history: [f32; IR_MAX_TAPS],
    history_idx: usize,
}

impl Default for Convolver {
    fn default() -> Self {
        Self::new(48000.0)
    }
}

impl Convolver {
    pub fn new(sample_rate: f32) -> Self {
        let mut conv = Self {
            enabled: false,
            wet_dry: 0.25,
            ir_profile: 0,
            sample_rate,
            taps: [0.0; IR_MAX_TAPS],
            tap_count: 1,
            history: [0.0; IR_MAX_TAPS],
            history_idx: 0,
        };
        conv.set_profile(0);
        conv
    }

    pub fn set_profile(&mut self, profile_id: usize) {
        self.ir_profile = profile_id;
        self.taps = [0.0; IR_MAX_TAPS];

        match profile_id {
            1 => {
                // Warm Studio Room (exponentially damped early reflections)
                self.tap_count = 128;
                let decay = 0.94f32;
                let mut amp = 0.5f32;
                self.taps[0] = 0.7; // Direct sound
                for i in 1..self.tap_count {
                    amp *= decay;
                    // Sparse reflections pattern
                    let sign = if (i % 7 == 0) || (i % 11 == 0) {
                        if (i % 2) == 0 { 1.0 } else { -1.0 }
                    } else {
                        0.0
                    };
                    self.taps[i] = sign * amp * 0.3;
                }
            }
            2 => {
                // Cinema Space (smooth multi-reflection reverberation)
                self.tap_count = 192;
                let decay = 0.965f32;
                let mut amp = 0.45f32;
                self.taps[0] = 0.6;
                for i in 1..self.tap_count {
                    amp *= decay;
                    let sign = if (i % 5 == 0) || (i % 13 == 0) || (i % 17 == 0) {
                        if (i % 3) == 0 { 1.0 } else { -1.0 }
                    } else {
                        0.0
                    };
                    self.taps[i] = sign * amp * 0.25;
                }
            }
            3 => {
                // Subwoofer Boundary Room Smoothing (low-frequency anti-standing wave)
                self.tap_count = 64;
                let decay = 0.91f32;
                let mut amp = 0.6f32;
                self.taps[0] = 0.8;
                for i in 1..self.tap_count {
                    amp *= decay;
                    let sign = if i % 8 == 0 { -0.35 } else if i % 16 == 0 { 0.2 } else { 0.0 };
                    self.taps[i] = sign * amp;
                }
            }
            _ => {
                // Profile 0: Flat Dirac Impulse (Identity)
                self.tap_count = 1;
                self.taps[0] = 1.0;
            }
        }

        // Normalize energy
        let mut sum_sq = 0.0f32;
        for i in 0..self.tap_count {
            sum_sq += self.taps[i] * self.taps[i];
        }
        if sum_sq > 0.0001 {
            let norm = 1.0 / sum_sq.sqrt();
            for i in 0..self.tap_count {
                self.taps[i] *= norm * 0.95;
            }
        }
    }

    pub fn reset(&mut self) {
        self.history = [0.0; IR_MAX_TAPS];
        self.history_idx = 0;
    }

    #[inline(always)]
    pub fn process_sample(&mut self, input: f32) -> f32 {
        if !self.enabled || self.wet_dry <= 0.001 {
            return input;
        }

        // Store sample in circular history
        self.history[self.history_idx] = input;

        // Compute FIR convolution sum
        let mut conv_out = 0.0f32;
        let mut read_idx = self.history_idx;

        for tap_idx in 0..self.tap_count {
            conv_out += self.history[read_idx] * self.taps[tap_idx];
            if read_idx == 0 {
                read_idx = IR_MAX_TAPS - 1;
            } else {
                read_idx -= 1;
            }
        }

        self.history_idx = (self.history_idx + 1) % IR_MAX_TAPS;

        // Mix wet and dry
        let wet = self.wet_dry.clamp(0.0, 1.0);
        let dry = 1.0 - wet;
        input * dry + conv_out * wet
    }
}
