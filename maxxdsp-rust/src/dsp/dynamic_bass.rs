use super::biquad::{BiquadCoefficients, BiquadFilter, FilterType};

#[derive(Debug, Clone)]
pub struct DynamicBass {
    sample_rate: f32,
    pub enabled: bool,
    pub frequency: f32,     // Sub cutoff / excitation frequency (e.g., 60-120 Hz)
    pub intensity: f32,     // 0.0 to 1.0 (wet mix / drive)
    pub dynamic_clamp: f32, // Dynamic headroom threshold

    bp_filter: BiquadFilter,
    hp_filter: BiquadFilter,

    envelope: f32,
    attack_coeff: f32,
    release_coeff: f32,
}

impl Default for DynamicBass {
    fn default() -> Self {
        Self::new(48000.0)
    }
}

impl DynamicBass {
    pub fn new(sample_rate: f32) -> Self {
        let mut db = Self {
            sample_rate,
            enabled: true,
            frequency: 80.0,
            intensity: 0.5,
            dynamic_clamp: 0.8,
            bp_filter: BiquadFilter::new(),
            hp_filter: BiquadFilter::new(),
            envelope: 0.0,
            attack_coeff: 0.0,
            release_coeff: 0.0,
        };
        db.recompute();
        db
    }

    pub fn set_sample_rate(&mut self, sample_rate: f32) {
        self.sample_rate = sample_rate;
        self.recompute();
    }

    pub fn set_parameters(&mut self, frequency: f32, intensity: f32) {
        self.frequency = frequency.clamp(40.0, 160.0);
        self.intensity = intensity.clamp(0.0, 1.0);
        self.recompute();
    }

    pub fn recompute(&mut self) {
        // Bandpass at target sub frequency (Q = 1.0)
        let bp_coeff = BiquadCoefficients::make_filter(
            FilterType::Bandpass,
            self.sample_rate,
            self.frequency,
            1.0,
            0.0,
        );
        self.bp_filter.set_coefficients(bp_coeff);

        // Highpass at 25 Hz to eliminate sub-rumble and DC from non-linearities
        let hp_coeff = BiquadCoefficients::make_filter(
            FilterType::Highpass,
            self.sample_rate,
            25.0,
            0.7071,
            0.0,
        );
        self.hp_filter.set_coefficients(hp_coeff);

        // Envelope detector coefficients (10ms attack, 80ms release)
        let att_samples = (10.0 * 0.001 * self.sample_rate).max(1.0);
        let rel_samples = (80.0 * 0.001 * self.sample_rate).max(1.0);
        self.attack_coeff = (-1.0 / att_samples).exp();
        self.release_coeff = (-1.0 / rel_samples).exp();
    }

    pub fn reset(&mut self) {
        self.bp_filter.reset();
        self.hp_filter.reset();
        self.envelope = 0.0;
    }

    #[inline(always)]
    pub fn process_sample(&mut self, input: f32) -> f32 {
        if !self.enabled || self.intensity <= 0.001 {
            return input;
        }

        // 1. Extract bass fundamental band
        let bass = self.bp_filter.process_sample(input);

        // 2. Track bass envelope for dynamic leveling
        let bass_abs = bass.abs();
        if bass_abs > self.envelope {
            self.envelope = self.attack_coeff * self.envelope + (1.0 - self.attack_coeff) * bass_abs;
        } else {
            self.envelope = self.release_coeff * self.envelope + (1.0 - self.release_coeff) * bass_abs;
        }

        // Dynamic attenuation factor to prevent distortion at high signal levels
        let dyn_gain = if self.envelope > self.dynamic_clamp {
            (self.dynamic_clamp / self.envelope).max(0.2)
        } else {
            1.0
        };

        // 3. Psychoacoustic Harmonic Generation (Chebyshev 2nd and 3rd harmonics + soft saturation)
        let drive = (bass * 2.0).clamp(-2.0, 2.0);
        // Harmonic 2: 2*x^2 - 1, Harmonic 3: 4*x^3 - 3*x
        let h2 = 2.0 * drive * drive - 1.0;
        let h3 = 4.0 * drive * drive * drive - 3.0 * drive;
        let combined_harmonics = (0.6 * h2 + 0.4 * h3).tanh();

        // 4. Remove DC / subsonic wobble
        let clean_harmonics = self.hp_filter.process_sample(combined_harmonics);

        // 5. Blend into main audio with dynamic scaling
        let bass_boost = clean_harmonics * self.intensity * dyn_gain * 0.5;
        input + bass_boost
    }
}
