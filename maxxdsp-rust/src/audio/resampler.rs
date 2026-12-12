#[derive(Debug, Clone)]
pub struct FractionalResampler {
    in_rate: u32,
    out_rate: u32,
    channels: usize,
    ratio: f64,
    phase: f64,
    history: Vec<f32>,
}

impl Default for FractionalResampler {
    fn default() -> Self {
        Self::new(48000, 48000, 2)
    }
}

impl FractionalResampler {
    pub fn new(in_rate: u32, out_rate: u32, channels: usize) -> Self {
        let mut r = Self {
            in_rate: in_rate.max(1),
            out_rate: out_rate.max(1),
            channels: channels.max(1),
            ratio: 1.0,
            phase: 0.0,
            history: vec![0.0f32; 4 * channels.max(1)],
        };
        r.configure(in_rate, out_rate, channels);
        r
    }

    pub fn configure(&mut self, in_rate: u32, out_rate: u32, channels: usize) {
        self.in_rate = in_rate.max(1);
        self.out_rate = out_rate.max(1);
        self.channels = channels.max(1);
        self.ratio = self.in_rate as f64 / self.out_rate as f64;
        self.phase = 0.0;
        self.history.clear();
        self.history.resize(4 * self.channels, 0.0f32);
    }

    pub fn reset(&mut self) {
        self.phase = 0.0;
        self.history.fill(0.0);
    }

    pub fn process(
        &mut self,
        input: &[f32],
        in_frames: usize,
        output: &mut [f32],
        out_frames: usize,
        drift_adj: f64,
    ) -> usize {
        if in_frames == 0 || out_frames == 0 {
            return 0;
        }

        let passthrough = self.in_rate == self.out_rate && drift_adj.abs() < 1e-7;
        if passthrough {
            let copy_frames = in_frames.min(out_frames);
            let copy_samples = copy_frames * self.channels;
            output[..copy_samples].copy_from_slice(&input[..copy_samples]);
            if out_frames > copy_frames {
                output[copy_samples..out_frames * self.channels].fill(0.0);
            }
            // Skip interpolation but still fall through so history stays continuous for when drift trim kicks in.
            self.phase = copy_frames as f64;
        }

        let step = self.ratio * (1.0 + drift_adj);
        let ch_count = self.channels;

        let get_sample = |hist: &[f32], frame_idx: isize, ch: usize| -> f32 {
            if frame_idx < 0 {
                let hist_idx = (4 + frame_idx) as usize;
                if hist_idx < 4 {
                    return hist[hist_idx * ch_count + ch];
                }
                return 0.0;
            }
            if frame_idx >= in_frames as isize {
                return input[(in_frames - 1) * ch_count + ch];
            }
            input[frame_idx as usize * ch_count + ch]
        };

        let render_frames = if passthrough { 0 } else { out_frames };
        for out_f in 0..render_frames {
            let in_base = self.phase.floor() as isize;
            let frac = (self.phase - in_base as f64) as f32;

            for ch in 0..ch_count {
                let y0 = get_sample(&self.history, in_base - 1, ch);
                let y1 = get_sample(&self.history, in_base + 0, ch);
                let y2 = get_sample(&self.history, in_base + 1, ch);
                let y3 = get_sample(&self.history, in_base + 2, ch);

                let a0 = -0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3;
                let a1 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
                let a2 = -0.5 * y0 + 0.5 * y2;
                let a3 = y1;

                output[out_f * ch_count + ch] = ((a0 * frac + a1) * frac + a2) * frac + a3;
            }

            self.phase += step;
        }

        let in_frames_consumed = self.phase.floor().max(0.0) as usize;
        self.phase -= in_frames_consumed as f64;

        // Save last 4 frames ending at in_frames_consumed - 1 into history
        let mut new_hist = [0.0f32; 16];
        for h in 0..4 {
            let src_frame = in_frames_consumed as isize - 4 + h as isize;
            for ch in 0..ch_count.min(4) {
                new_hist[h * ch_count + ch] = get_sample(&self.history, src_frame, ch);
            }
        }
        for (i, val) in new_hist[..4 * ch_count].iter().enumerate() {
            self.history[i] = *val;
        }

        in_frames_consumed
    }
}
