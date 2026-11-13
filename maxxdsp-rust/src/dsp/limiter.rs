#[derive(Debug, Clone)]
pub struct PeakLimiter {
    sample_rate: f32,
    threshold: f32,
    attack_coeff: f32,
    release_coeff: f32,
    envelope: f32,
}

impl Default for PeakLimiter {
    fn default() -> Self {
        Self {
            sample_rate: 48000.0,
            threshold: 10.0f32.powf(-0.1 / 20.0), // -0.1 dBFS
            attack_coeff: 0.0,
            release_coeff: 0.0,
            envelope: 0.0,
        }
    }
}

impl PeakLimiter {
    pub fn new(sample_rate: f32, threshold_db: f32, attack_ms: f32, release_ms: f32) -> Self {
        let mut limiter = Self {
            sample_rate,
            threshold: 10.0f32.powf(threshold_db / 20.0),
            attack_coeff: 0.0,
            release_coeff: 0.0,
            envelope: 0.0,
        };
        limiter.configure(threshold_db, attack_ms, release_ms);
        limiter
    }

    pub fn configure(&mut self, threshold_db: f32, attack_ms: f32, release_ms: f32) {
        self.threshold = 10.0f32.powf(threshold_db / 20.0);
        let att_samples = (attack_ms * 0.001 * self.sample_rate).max(1.0);
        let rel_samples = (release_ms * 0.001 * self.sample_rate).max(1.0);
        self.attack_coeff = (-1.0 / att_samples).exp();
        self.release_coeff = (-1.0 / rel_samples).exp();
    }

    pub fn reset(&mut self) {
        self.envelope = 0.0;
    }

    #[inline(always)]
    pub fn process_sample(&mut self, input: f32) -> f32 {
        let peak = input.abs();
        let target = if peak > self.envelope {
            self.attack_coeff * self.envelope + (1.0 - self.attack_coeff) * peak
        } else {
            self.release_coeff * self.envelope + (1.0 - self.release_coeff) * peak
        };
        self.envelope = target;

        let gain = if self.envelope > self.threshold {
            self.threshold / self.envelope
        } else {
            1.0
        };

        // Smooth soft saturation knee
        let scaled = input * gain;
        (scaled * 0.95).tanh() / 0.95
    }
}
