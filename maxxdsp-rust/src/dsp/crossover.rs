use super::biquad::{BiquadCoefficients, BiquadFilter, FilterType};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CrossoverOrder {
    SecondOrder = 2, // 12 dB/oct
    FourthOrder = 4, // 24 dB/oct
    EighthOrder = 8, // 48 dB/oct (Brickwall)
}

#[derive(Debug, Clone)]
pub struct LinkwitzRileyCrossover {
    lp1: BiquadFilter,
    lp2: BiquadFilter,
    lp3: BiquadFilter,
    lp4: BiquadFilter,
    hp1: BiquadFilter,
    hp2: BiquadFilter,
    order: CrossoverOrder,
    bypass_lp: bool,
    bypass_hp: bool,
}

impl Default for LinkwitzRileyCrossover {
    fn default() -> Self {
        Self {
            lp1: BiquadFilter::new(),
            lp2: BiquadFilter::new(),
            lp3: BiquadFilter::new(),
            lp4: BiquadFilter::new(),
            hp1: BiquadFilter::new(),
            hp2: BiquadFilter::new(),
            order: CrossoverOrder::FourthOrder,
            bypass_lp: false,
            bypass_hp: false,
        }
    }
}

impl LinkwitzRileyCrossover {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn configure(
        &mut self,
        sample_rate: f32,
        low_pass_freq: f32,
        high_pass_freq: f32,
        order: CrossoverOrder,
        knee_q: f32,
        bypass_lp: bool,
        bypass_hp: bool,
    ) {
        self.order = order;
        self.bypass_lp = bypass_lp;
        self.bypass_hp = bypass_hp;

        let lp_coeffs = BiquadCoefficients::make_filter(
            FilterType::Lowpass,
            sample_rate,
            low_pass_freq,
            knee_q,
            0.0,
        );
        self.lp1.set_coefficients(lp_coeffs);
        self.lp2.set_coefficients(lp_coeffs);
        self.lp3.set_coefficients(lp_coeffs);
        self.lp4.set_coefficients(lp_coeffs);

        let hp_coeffs = BiquadCoefficients::make_filter(
            FilterType::Highpass,
            sample_rate,
            high_pass_freq,
            0.70710678,
            0.0,
        );
        self.hp1.set_coefficients(hp_coeffs);
        self.hp2.set_coefficients(hp_coeffs);
    }

    pub fn reset(&mut self) {
        self.lp1.reset();
        self.lp2.reset();
        self.lp3.reset();
        self.lp4.reset();
        self.hp1.reset();
        self.hp2.reset();
    }

    #[inline(always)]
    pub fn process_sample(&mut self, input: f32) -> (f32, f32) {
        let low = if self.bypass_lp {
            input
        } else {
            match self.order {
                CrossoverOrder::SecondOrder => self.lp1.process_sample(input),
                CrossoverOrder::FourthOrder => {
                    self.lp2.process_sample(self.lp1.process_sample(input))
                }
                CrossoverOrder::EighthOrder => {
                    let s1 = self.lp1.process_sample(input);
                    let s2 = self.lp2.process_sample(s1);
                    let s3 = self.lp3.process_sample(s2);
                    self.lp4.process_sample(s3)
                }
            }
        };

        let high = if self.bypass_hp {
            input
        } else {
            self.hp2.process_sample(self.hp1.process_sample(input))
        };

        (low, high)
    }
}
