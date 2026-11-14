#[derive(Debug, Clone)]
pub struct DynamicsCompressor {
    sample_rate: f32,
    pub enabled: bool,
    pub threshold_db: f32,
    pub ratio: f32,
    pub attack_ms: f32,
    pub release_ms: f32,
    pub knee_db: f32,
    pub makeup_gain_db: f32,

    envelope_db: f32,
    attack_coeff: f32,
    release_coeff: f32,
    pub last_gr_db: f32,
}

impl Default for DynamicsCompressor {
    fn default() -> Self {
        Self::new(48000.0)
    }
}

impl DynamicsCompressor {
    pub fn new(sample_rate: f32) -> Self {
        let mut comp = Self {
            sample_rate,
            enabled: true,
            threshold_db: -18.0,
            ratio: 3.0,
            attack_ms: 10.0,
            release_ms: 120.0,
            knee_db: 6.0,
            makeup_gain_db: 2.0,
            envelope_db: -90.0,
            attack_coeff: 0.0,
            release_coeff: 0.0,
            last_gr_db: 0.0,
        };
        comp.recompute();
        comp
    }

    pub fn set_parameters(
        &mut self,
        threshold_db: f32,
        ratio: f32,
        attack_ms: f32,
        release_ms: f32,
        knee_db: f32,
        makeup_gain_db: f32,
    ) {
        self.threshold_db = threshold_db.clamp(-50.0, 0.0);
        self.ratio = ratio.clamp(1.0, 20.0);
        self.attack_ms = attack_ms.clamp(0.1, 200.0);
        self.release_ms = release_ms.clamp(5.0, 1500.0);
        self.knee_db = knee_db.clamp(0.0, 18.0);
        self.makeup_gain_db = makeup_gain_db.clamp(0.0, 24.0);
        self.recompute();
    }

    pub fn recompute(&mut self) {
        let att_samples = (self.attack_ms * 0.001 * self.sample_rate).max(1.0);
        let rel_samples = (self.release_ms * 0.001 * self.sample_rate).max(1.0);
        self.attack_coeff = (-1.0 / att_samples).exp();
        self.release_coeff = (-1.0 / rel_samples).exp();
    }

    pub fn reset(&mut self) {
        self.envelope_db = -90.0;
        self.last_gr_db = 0.0;
    }

    #[inline(always)]
    pub fn process_sample(&mut self, input: f32) -> (f32, f32) {
        if !self.enabled {
            self.last_gr_db = 0.0;
            return (input, 0.0);
        }

        // 1. Level detection in dB domain
        let abs_val = input.abs().max(1.0e-5);
        let input_db = 20.0 * abs_val.log10();

        // 2. Ballistics envelope smoothing
        if input_db > self.envelope_db {
            self.envelope_db = self.attack_coeff * self.envelope_db + (1.0 - self.attack_coeff) * input_db;
        } else {
            self.envelope_db = self.release_coeff * self.envelope_db + (1.0 - self.release_coeff) * input_db;
        }

        // 3. Static characteristic curve with soft-knee
        let half_knee = self.knee_db * 0.5;
        let diff = self.envelope_db - self.threshold_db;

        let output_target_db = if diff < -half_knee {
            // Below knee: linear 1:1
            self.envelope_db
        } else if diff > half_knee {
            // Above knee: full compression ratio
            self.threshold_db + diff / self.ratio
        } else {
            // Inside soft knee: quadratic spline interpolation
            let norm = diff + half_knee;
            self.envelope_db + (1.0 / self.ratio - 1.0) * (norm * norm) / (2.0 * self.knee_db)
        };

        // Gain reduction is the delta between target and input envelope
        let gr_db = (output_target_db - self.envelope_db).min(0.0);
        self.last_gr_db = gr_db;

        // Apply gain reduction + makeup gain
        let total_gain_db = gr_db + self.makeup_gain_db;
        let linear_gain = 10.0f32.powf(total_gain_db / 20.0);

        (input * linear_gain, gr_db)
    }
}
