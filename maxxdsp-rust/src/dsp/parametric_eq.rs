use super::biquad::{BiquadCoefficients, BiquadFilter, FilterType};

pub const NUM_EQ_BANDS: usize = 10;
pub const DEFAULT_EQ_FREQS: [f32; NUM_EQ_BANDS] = [
    31.0, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0,
];

#[derive(Debug, Clone)]
pub struct ParametricBand {
    pub frequency: f32,
    pub gain_db: f32,
    pub q: f32,
    pub filter_type: FilterType,
    pub enabled: bool,
    filter: BiquadFilter,
}

impl ParametricBand {
    pub fn new(frequency: f32, filter_type: FilterType) -> Self {
        Self {
            frequency,
            gain_db: 0.0,
            q: 1.414,
            filter_type,
            enabled: true,
            filter: BiquadFilter::new(),
        }
    }

    pub fn update(&mut self, sample_rate: f32) {
        if !self.enabled || self.gain_db.abs() < 0.01 {
            self.filter.set_coefficients(BiquadCoefficients::default());
        } else {
            let coeffs = BiquadCoefficients::make_filter(
                self.filter_type,
                sample_rate,
                self.frequency,
                self.q,
                self.gain_db,
            );
            self.filter.set_coefficients(coeffs);
        }
    }

    #[inline(always)]
    pub fn process_sample(&mut self, input: f32) -> f32 {
        if self.enabled && self.gain_db.abs() >= 0.01 {
            self.filter.process_sample(input)
        } else {
            input
        }
    }

    pub fn reset(&mut self) {
        self.filter.reset();
    }
}

#[derive(Debug, Clone)]
pub struct ParametricEq {
    sample_rate: f32,
    pub bands: [ParametricBand; NUM_EQ_BANDS],
    pub enabled: bool,
}

impl Default for ParametricEq {
    fn default() -> Self {
        Self::new(48000.0)
    }
}

impl ParametricEq {
    pub fn new(sample_rate: f32) -> Self {
        let mut eq = Self {
            sample_rate,
            bands: [
                ParametricBand::new(DEFAULT_EQ_FREQS[0], FilterType::LowShelf),
                ParametricBand::new(DEFAULT_EQ_FREQS[1], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[2], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[3], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[4], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[5], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[6], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[7], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[8], FilterType::Peaking),
                ParametricBand::new(DEFAULT_EQ_FREQS[9], FilterType::HighShelf),
            ],
            enabled: true,
        };
        eq.recompute();
        eq
    }

    pub fn set_sample_rate(&mut self, sample_rate: f32) {
        self.sample_rate = sample_rate;
        self.recompute();
    }

    pub fn set_band_gain(&mut self, band_idx: usize, gain_db: f32) {
        if band_idx < NUM_EQ_BANDS {
            self.bands[band_idx].gain_db = gain_db.clamp(-15.0, 15.0);
            self.bands[band_idx].update(self.sample_rate);
        }
    }

    pub fn set_band_freq(&mut self, band_idx: usize, freq: f32) {
        if band_idx < NUM_EQ_BANDS {
            self.bands[band_idx].frequency = freq.clamp(20.0, self.sample_rate * 0.49);
            self.bands[band_idx].update(self.sample_rate);
        }
    }

    pub fn set_band_q(&mut self, band_idx: usize, q: f32) {
        if band_idx < NUM_EQ_BANDS {
            self.bands[band_idx].q = q.clamp(0.1, 10.0);
            self.bands[band_idx].update(self.sample_rate);
        }
    }

    pub fn set_band_enabled(&mut self, band_idx: usize, enabled: bool) {
        if band_idx < NUM_EQ_BANDS {
            self.bands[band_idx].enabled = enabled;
            self.bands[band_idx].update(self.sample_rate);
        }
    }

    pub fn recompute(&mut self) {
        for band in self.bands.iter_mut() {
            band.update(self.sample_rate);
        }
    }

    pub fn reset(&mut self) {
        for band in self.bands.iter_mut() {
            band.reset();
        }
    }

    #[inline(always)]
    pub fn process_sample(&mut self, mut sample: f32) -> f32 {
        if !self.enabled {
            return sample;
        }
        for band in self.bands.iter_mut() {
            sample = band.process_sample(sample);
        }
        sample
    }

    pub fn load_preset(&mut self, preset_name: &str) {
        let gains: [f32; NUM_EQ_BANDS] = match preset_name {
            "Bass Punch" => [5.0, 4.0, 2.5, 0.5, -1.0, 0.0, 1.0, 2.0, 2.5, 3.0],
            "Studio Master" => [1.5, 1.0, 0.5, 0.0, 0.0, 0.5, 1.0, 1.5, 2.0, 2.5],
            "Vocal Clarity" => [-2.0, -1.0, 0.0, 0.5, 1.5, 3.0, 3.5, 2.0, 1.0, 0.5],
            "Electronic Club" => [6.0, 5.0, 3.0, 0.0, -1.5, 0.0, 1.5, 3.0, 4.0, 4.5],
            "Cinema Impact" => [6.5, 5.5, 3.0, 1.0, 0.0, 0.0, 1.5, 2.5, 3.5, 4.0],
            _ => [0.0; NUM_EQ_BANDS], // Flat
        };
        for (i, &g) in gains.iter().enumerate() {
            self.set_band_gain(i, g);
        }
    }
}
