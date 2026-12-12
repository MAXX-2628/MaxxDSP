use std::sync::atomic::{AtomicUsize, Ordering};

pub struct SpscRingBuffer<T: Copy + Default> {
    buffer: Vec<T>,
    capacity: usize,
    mask: usize,
    write_idx: AtomicUsize,
    read_idx: AtomicUsize,
}

impl<T: Copy + Default> SpscRingBuffer<T> {
    pub fn new(capacity: usize) -> Self {
        let cap = capacity.max(16).next_power_of_two();
        let mask = cap - 1;
        let mut buffer = Vec::with_capacity(cap);
        buffer.resize(cap, T::default());

        Self {
            buffer,
            capacity: cap,
            mask,
            write_idx: AtomicUsize::new(0),
            read_idx: AtomicUsize::new(0),
        }
    }

    #[inline]
    pub fn capacity(&self) -> usize {
        self.capacity
    }

    #[inline]
    pub fn available_to_read(&self) -> usize {
        let w = self.write_idx.load(Ordering::Acquire);
        let r = self.read_idx.load(Ordering::Relaxed);
        w.wrapping_sub(r)
    }

    #[inline]
    pub fn available_to_write(&self) -> usize {
        let r = self.read_idx.load(Ordering::Acquire);
        let w = self.write_idx.load(Ordering::Relaxed);
        self.capacity - w.wrapping_sub(r)
    }

    pub fn write(&mut self, data: &[T]) -> usize {
        let writeable = data.len().min(self.available_to_write());
        if writeable == 0 {
            return 0;
        }

        let w = self.write_idx.load(Ordering::Relaxed);
        let idx = w & self.mask;
        let first_part = writeable.min(self.capacity - idx);
        let second_part = writeable - first_part;

        self.buffer[idx..idx + first_part].copy_from_slice(&data[..first_part]);
        if second_part > 0 {
            self.buffer[..second_part].copy_from_slice(&data[first_part..writeable]);
        }

        self.write_idx.store(w.wrapping_add(writeable), Ordering::Release);
        writeable
    }

    pub fn read(&mut self, out_data: &mut [T]) -> usize {
        let readable = out_data.len().min(self.available_to_read());
        if readable == 0 {
            return 0;
        }

        let r = self.read_idx.load(Ordering::Relaxed);
        let idx = r & self.mask;
        let first_part = readable.min(self.capacity - idx);
        let second_part = readable - first_part;

        out_data[..first_part].copy_from_slice(&self.buffer[idx..idx + first_part]);
        if second_part > 0 {
            out_data[first_part..readable].copy_from_slice(&self.buffer[..second_part]);
        }

        self.read_idx.store(r.wrapping_add(readable), Ordering::Release);
        readable
    }

    pub fn peek(&self, out_data: &mut [T]) -> usize {
        let readable = out_data.len().min(self.available_to_read());
        if readable == 0 {
            return 0;
        }

        let r = self.read_idx.load(Ordering::Relaxed);
        let idx = r & self.mask;
        let first_part = readable.min(self.capacity - idx);
        let second_part = readable - first_part;

        out_data[..first_part].copy_from_slice(&self.buffer[idx..idx + first_part]);
        if second_part > 0 {
            out_data[first_part..readable].copy_from_slice(&self.buffer[..second_part]);
        }

        readable
    }

    pub fn discard(&self, count: usize) -> usize {
        let discardable = count.min(self.available_to_read());
        if discardable == 0 {
            return 0;
        }

        let r = self.read_idx.load(Ordering::Relaxed);
        self.read_idx.store(r.wrapping_add(discardable), Ordering::Release);
        discardable
    }

    pub fn reset(&mut self) {
        self.write_idx.store(0, Ordering::Relaxed);
        self.read_idx.store(0, Ordering::Relaxed);
    }
}
