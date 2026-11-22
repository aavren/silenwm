#[derive(Debug, Clone, Copy)]
pub struct Rect {
    pub x: i32,
    pub y: i32,
    pub width: u32,
    pub height: u32,
}

pub fn master_stack(
    area: Rect,
    window_count: usize,
    master_ratio: f32,
    outer_gap: u32,
    inner_gap: u32,
) -> Vec<Rect> {
    if window_count == 0 {
        return Vec::new();
    }

    let gap = outer_gap.min(area.width / 2).min(area.height / 2);

    let usable = Rect {
        x: area.x + gap as i32,
        y: area.y + gap as i32,
        width: area.width.saturating_sub(gap * 2),
        height: area.height.saturating_sub(gap * 2),
    };

    if window_count == 1 {
        return vec![usable];
    }

    let ratio = master_ratio.clamp(0.1, 0.9);

    let master_width = ((usable.width.saturating_sub(inner_gap) as f32) * ratio).round() as u32;

    let stack_width = usable.width.saturating_sub(master_width + inner_gap);

    let stack_count = window_count - 1;
    let total_gaps = inner_gap.saturating_mul((stack_count - 1) as u32);

    let available_height = usable.height.saturating_sub(total_gaps);

    let base_height = available_height / stack_count as u32;
    let remainder = available_height % stack_count as u32;

    let mut windows = Vec::new();

    // Master window
    windows.push(Rect {
        x: usable.x,
        y: usable.y,
        width: master_width,
        height: usable.height,
    });

    // Stack windows
    let mut current_y = usable.y;

    for i in 0..stack_count {
        let height = base_height + u32::from((i as u32) < remainder);

        windows.push(Rect {
            x: usable.x + (master_width + inner_gap) as i32,
            y: current_y,
            width: stack_width,
            height,
        });

        current_y += (height + inner_gap) as i32;
    }

    windows
}

#[cfg(test)]
mod tests {
    use super::*;

    fn area() -> Rect {
        Rect {
            x: 0,
            y: 0,
            width: 1920,
            height: 1080,
        }
    }

    #[test]
    fn no_windows_returns_no_rects() {
        assert!(master_stack(area(), 0, 0.6, 8, 6).is_empty());
    }

    #[test]
    fn one_window_uses_the_usable_area() {
        let rects = master_stack(area(), 1, 0.6, 8, 6);
        assert_eq!(rects.len(), 1);
        assert_eq!(rects[0].x, 8);
        assert_eq!(rects[0].y, 8);
        assert_eq!(rects[0].width, 1904);
        assert_eq!(rects[0].height, 1064);
    }

    #[test]
    fn master_and_stack_fill_the_usable_area() {
        let rects = master_stack(area(), 3, 0.6, 8, 6);
        assert_eq!(rects.len(), 3);

        let master = rects[0];
        assert_eq!(master.x, 8);
        assert_eq!(master.y, 8);
        assert_eq!(master.height, 1064);

        let stack_width = 1904 - master.width - 6;
        assert_eq!(rects[1].x, 8 + master.width as i32 + 6);
        assert_eq!(rects[1].width, stack_width);
        assert_eq!(rects[2].width, stack_width);
        assert_eq!(rects[1].height + rects[2].height + 6, 1064);
        assert_eq!(rects[2].y, rects[1].y + rects[1].height as i32 + 6);
    }

    #[test]
    fn ratio_is_clamped() {
        let low = master_stack(area(), 2, 0.0, 0, 0);
        let high = master_stack(area(), 2, 1.0, 0, 0);
        assert_eq!(low[0].width, 192);
        assert_eq!(high[0].width, 1728);
    }

    #[test]
    fn gaps_never_exceed_the_area() {
        let tiny = Rect {
            x: 0,
            y: 0,
            width: 4,
            height: 4,
        };
        let rects = master_stack(tiny, 2, 0.6, 100, 100);
        assert_eq!(rects.len(), 2);
        assert!(rects.iter().all(|rect| rect.width <= 4 && rect.height <= 4));
    }
}
