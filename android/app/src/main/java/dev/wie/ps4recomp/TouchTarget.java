package dev.wie.ps4recomp;

/**
 * Hit-tests the rendered game, never the Android overlay. Coordinates are in a
 * small 16:9 sample of the current blit. Unknown layouts keep the SDL path.
 */
final class TouchTarget {
    static final int W = 384, H = 216;
    static final int PASS = 0, BLOCK = 1, CONFIRM = 2, MOVE = 3, BACK = 4, DETAILS = 5;
    final int[] pixels = new int[W * H];
    int dx, dy;
    boolean onMap;
    private int centerX, centerY, radius;
    private static final float STEP_X = 16.5f, STEP_Y = 9.2f, DEPTH = 500f;
    private int goalX, goalY;
    private final int[] patch = new int[15 * 15];

    static int[] viewport(int width, int height, int scale) {
        // Match FitImage / SmartFitImage in vk_presenter_android.cpp.
        int w = width, h = height;
        if (scale != 0) {
            float cap = scale == 1 ? 1.12f : 1f;
            w = Math.min(width, (int) (height * (16f / 9) * cap));
            h = Math.min(height, (int) (width * (9f / 16) * cap));
        }
        return new int[]{(width - w) / 2, (height - h) / 2, w, h};
    }

    private int blue(int left, int top, int w, int h) {
        int sum = 0;
        for (int y = top; y < top + h; y++)
            for (int i = y * W + left; i < y * W + left + w; i++)
                sum += pixels[i] & 255;
        return sum / (w * h);
    }

    private int cyan(int left, int top, int w, int h) {
        int count = 0;
        for (int y = top; y < top + h; y++) {
            for (int i = y * W + left; i < y * W + left + w; i++) {
                int c = pixels[i], r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
                if (b > 120 && g > 88 && b > r + 26) count++;
            }
        }
        return count;
    }

    private boolean titleLogo() {
        int warm = 0;
        for (int y = 35; y < 86; y++) {
            for (int x = 92; x < 219; x++) {
                int p = pixels[y * W + x];
                if (((p >> 16) & 255) > 207 && ((p >> 8) & 255) > 90 && (p & 255) < 110)
                    warm++;
            }
        }
        return warm > 800;
    }

    private boolean rule(int x, int y, int width) {
        for (int i = -1; i <= 1; i++)
            if (cyan(x, y + i, width, 1) >= width * .76f) return true;
        return false;
    }

    private int select(int current, int target, boolean horizontal) {
        if (target == current) return CONFIRM;
        if (horizontal) dx = target - current;
        else dy = target - current;
        return MOVE;
    }

    // Brightness of the selected row varies with the original game's pulse animation.
    private int rows(int x, int y, int left, int right, int first, int pitch, int count) {
        int top = first - pitch / 2;
        if (x < left || x > right || y < top || y >= top + pitch * count) return BLOCK;
        int best = -1, second = -1, active = -1;
        for (int i = 0; i < count; i++) {
            int value = blue(left + 10, first + pitch * i - 4, right - left - 20, 9);
            if (value > best) {
                second = best;
                best = value;
                active = i;
            } else second = Math.max(second, value);
        }
        if (best < 85 || best - second < 10) return BLOCK;
        int action = select(active, (y - top) / pitch, false);
        // The seven-item map command list wraps in both directions.
        if (count == 7 && Math.abs(dy) > 3) dy -= Integer.signum(dy) * count;
        return action;
    }

    private int gold(int left, int top, int width, int height) {
        int count = 0;
        for (int y = top; y < top + height; y++) {
            for (int x = left; x < left + width; x++) {
                int p = pixels[y * W + x], r = (p >> 16) & 255;
                if (r > 115 && ((p >> 8) & 255) > 72 && r - (p & 255) > 65) count++;
            }
        }
        return count;
    }

    // SELECT-WEAPON and the fourth status tab share a gold table header and a
    // divider above the cost panel. The row itself stays dark when selected.
    private boolean weaponTable() {
        return gold(43, 51, 40, 10) > 16 && gold(126, 51, 220, 10) > 70
                && gold(32, 138, 50, 49) > 55 && cyan(28, 129, 320, 6) > 145;
    }

    private boolean weaponName(int center) {
        int letters = 0;
        for (int y = center - 3; y <= center + 3; y++) {
            for (int x = 48; x < 120; x++) {
                int p = pixels[y * W + x], r = (p >> 16) & 255;
                // Disabled entries still have dim grey text and can be inspected.
                if (r > 48 && Math.abs((p & 255) - r) < 34 && ++letters >= 10) return true;
            }
        }
        return false;
    }

    private int border(int left, int y, int width) {
        int peak = 0;
        for (int offset = -1; offset <= 1; offset++)
            peak = Math.max(peak, blue(left, y + offset, width, 1));
        return peak;
    }

    private int outlinedRows(int y, int first, int count, int left, int width, boolean weapons) {
        int row = (y - first + 5) / 11;
        if (y < first - 5 || row >= count || (weapons && !weaponName(first + row * 11))) return BLOCK;
        int active = -1, best = 0, second = 0;
        for (int i = 0; i < count; i++) {
            int center = first + i * 11;
            if (weapons && !weaponName(center)) continue;
            // Check both edges so the adjacent row cannot borrow the selected border.
            int value = Math.min(border(left, center - 5, width), border(left, center + 5, width));
            if (value > best) {
                second = best;
                best = value;
                active = i;
            } else {
                second = Math.max(second, value);
            }
        }
        if (best < 81 || best - second < 13) return BLOCK;
        return select(active, row, false);
    }

    // The four commands below the battle forecast wrap. Move one step at a
    // time across the ends, because support may be disabled and skipped.
    private int forecast(int x, int y) {
        if (x < 95 || x >= 351 || y < 175 || y >= 193) return BLOCK;
        int active = -1, best = 0, next = 0;
        for (int i = 0; i < 4; i++) {
            int glow = cyan(96 + i * 64, 176, 60, 15);
            if (glow > best) {
                next = best;
                best = glow;
                active = i;
            } else next = Math.max(next, glow);
        }
        if (best < 245 || best - next < 42) return BLOCK;
        int action = select(active, (x - 95) / 64, true);
        if (Math.abs(dx) == 3) dx = -Integer.signum(dx);
        return action;
    }

    private boolean unitRow(int y) {
        return cyan(296, y - 4, 10, 9) > 9 && cyan(345, y - 4, 10, 9) > 9;
    }

    int tap(int x, int y) {
        dx = dy = 0;
        onMap = false;
        radius = 0;
        if (x < 0 || y < 0 || x >= W || y >= H) return BLOCK;
        // Modal yes/no: changing the highlighted answer is never a confirmation.
        if (cyan(68, 69, 60, 23) > 210 && blue(105, 100, 174, 9) < 99) {
            int yes = cyan(127, 110, 58, 20), no = cyan(199, 110, 58, 20);
            if (Math.max(yes, no) > 65 && Math.min(yes, no) < 35) {
                if (y < 108 || y > 131 || x < 122 || x > 261 || Math.abs(x - 192) < 5) return BLOCK;
                return select(yes > no ? 0 : 1, x < 192 ? 0 : 1, true);
            }
        }
        if (weaponTable()) {
            // Leave the top tab strip to the normal status page handler.
            if (y >= 32) {
                if (y >= 190 && y <= 204) {
                    if (x >= 48 && x < 65) return BACK;
                    if (x >= 65 && x < 89) return DETAILS;
                    if (x >= 26 && x < 48 && cyan(200, 10, 70, 18) < 100) return CONFIRM;
                }
                if (x < 27 || x > 356) return BLOCK;
                return outlinedRows(y, 65, 6, 32, 320, true);
            }
            if (cyan(200, 10, 70, 18) < 100) return BLOCK;
        }
        // The counterattack action popup precedes the weapon list.
        if (cyan(45, 48, 83, 10) > 100 && cyan(38, 155, 99, 5) > 50
                && gold(47, 108, 83, 35) > 82) {
            if (x < 41 || x > 135) return BLOCK;
            return outlinedRows(y, 67, 4, 44, 88, false);
        }
        if (y >= 175 && y < 193 && cyan(197, 5, 166, 19) > 500
                && cyan(96, 176, 254, 15) > 595 && gold(294, 179, 52, 12) > 12) {
            return forecast(x, y);
        }
        // A dialogue window at the bottom takes priority over the radar behind it.
        if (y > 153 && cyan(100, 151, 172, 13) > 220 && blue(110, 173, 146, 17) < 110)
            return CONFIRM;
        // COMMAND has different origins for an empty square and a unit.
        if (rule(293, 31, 61) && rule(293, 74, 61) && rule(293, 116, 61)) {
            return rows(x, y, 282, 366, 37, 14, 7);
        }
        if ((rule(302, 26, 43) || rule(302, 40, 43)) && unitRow(33) && unitRow(47)) {
            int n = 2;
            while (n < 6 && unitRow(33 + n * 14)) n++;
            return rows(x, y, 294, 356, 33, 14, n);
        }
        // Four horizontal unit / pilot / machine / weapon tabs and footer.
        if (cyan(30, 11, 243, 17) > 1750 && blue(85, 188, 200, 12) < 95) {
            if (y >= 187 && y <= 205) {
                if (x >= 46 && x < 64) return BACK;
                if (x >= 64 && x < 89) return DETAILS;
            }
            if (y < 32 && x >= 28 && x < 276) {
                int best = 0, current = 0;
                for (int i = 0; i < 4; i++) {
                    int value = blue(38 + 62 * i, 13, 44, 9);
                    if (value > best) { best = value; current = i; }
                }
                if (best > 103) return select(current, (x - 28) / 62, true);
                return BLOCK;
            }
        }
        // Stacked scenario and difficulty cards. Include the original footer buttons.
        if (cyan(102, 30, 74, 15) > 170 && cyan(106, 59, 5, 93) > 28
                && blue(135, 165, 100, 10) < 65) {
            if (y >= 151 && y < 168 && x >= 113 && x < 171) return x < 143 ? CONFIRM : BACK;
            return rows(x, y, 108, 275, 74, 31, 3);
        }
        if (cyan(60, 50, 64, 17) > 108 && cyan(65, 74, 4, 67) > 38
                && blue(102, 154, 170, 9) < 65) {
            if (y >= 139 && y < 155 && x >= 75 && x < 133) return x < 104 ? CONFIRM : BACK;
            return rows(x, y, 66, 318, 90, 32, 2);
        }
        if (titleLogo() && cyan(140, 154, 104, 36) > 480 && cyan(145, 135, 92, 10) > 140
                && blue(166, 136, 50, 8) > 75 && blue(166, 178, 50, 8) > 68) {
            return rows(x, y, 148, 236, 140, 14, 4);
        }
        if (radar()) {
            onMap = true;
            return map(x, y);
        }
        return PASS;
    }

    boolean radar() {
        return cyan(324, 13, 9, 9) > 23 && cyan(307, 32, 9, 9) > 22
                && cyan(346, 33, 9, 9) > 12 && cyan(325, 54, 9, 9) > 8;
    }

    // The three exposed corners remain visible even with a unit over the top corner.
    private final byte[] marks = new byte[W * H];

    private int map(int tx, int ty) {
        for (int i = 0; i < marks.length; i++) {
            int p = pixels[i], r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            boolean white = r > 150 && r < 253 && b >= r - 12 && b <= r + 22 && Math.abs(g - r) < 10;
            boolean ally = b > 135 && b - r > 110 && g - r > 68 && r < 62 && g < 163;
            boolean enemy = r > 118 && r - g > 65 && r - b > 60;
            marks[i] = (byte) (white ? 1 : ally ? 2 : enemy ? 3 : 0);
        }
        int best = 0;
        centerX = centerY = radius = 0;
        for (int y = 28; y < H - 7; y++) {
            for (int x = 28; x < W - 28; x++) {
                int bottom = y * W + x;
                byte color = marks[bottom];
                if (color == 0 || marks[bottom + W * 3] == color) continue;
                if (x >= 300 && y < 68) continue; // Radar, not a map cursor.
                for (int r = 11; r <= 21; r++) {
                    int middle = bottom - Math.round(r * .55f) * W;
                    for (int tilt = -4; tilt <= 4; tilt++) {
                        int left = middle - r + tilt * W, right = middle + r - tilt * W;
                        if (marks[left] != color || marks[right] != color) continue;
                        int score = corner(left, color, 1, 0) + corner(right, color, -1, 0)
                                + corner(bottom, color, 0, -1);
                        // An empty cursor has a fourth visible arrow. Allow slight
                        // foreshortening on the far side of the diamond.
                        if (color == 1 && score >= 11) {
                            int top = middle - (bottom - middle);
                            int peak = 0;
                            for (int row = 0; row <= 3; row++)
                                peak = Math.max(peak, corner(top + row * W, color, 0, 1));
                            score += peak;
                        }
                        if (score > best) {
                            best = score;
                            centerX = x;
                            centerY = middle / W;
                            radius = r;
                        }
                    }
                }
            }
        }
        // A missing cursor must never turn a distant tap into a blind confirm.
        if (best < 16) {
            radius = 0;
            return BLOCK;
        }
        return project(tx, ty);
    }

    int project(int tx, int ty) {
        if (radius == 0 || tx < 0 || tx >= W || ty < 0 || ty >= H) return BLOCK;
        // Undo perspective before resolving the two diagonal grid axes.
        // The default camera projects one step at screen center to (16.5, 9.2).
        float start = 1f + (centerY - H / 2f) / DEPTH;
        float end = 1f + (ty - H / 2f) / DEPTH;
        float horizontal = ((tx - W / 2f) / end - (centerX - W / 2f) / start) / STEP_X;
        float vertical = ((ty - H / 2f) / end - (centerY - H / 2f) / start) / STEP_Y;
        dx = Math.round((horizontal + vertical) * .5f);
        dy = Math.round((vertical - horizontal) * .5f);
        if (dx == 0 && dy == 0) return CONFIRM;
        return MOVE;
    }

    // The camera scrolls when a unit approaches the screen boundary. Save a
    // sparse patch around the destination cell before any directions are sent.
    void rememberCell() {
        float start = 1f + (centerY - H / 2f) / DEPTH;
        float x = (centerX - W / 2f) / start + (dx - dy) * STEP_X;
        float y = (centerY - H / 2f) / start + (dx + dy) * STEP_Y;
        float scale = DEPTH / (DEPTH - y);
        goalX = Math.round(W / 2f + x * scale);
        goalY = Math.round(H / 2f + y * scale);
        int index = 0;
        for (int j = -21; j <= 21; j += 3)
            for (int i = -21; i <= 21; i += 3)
                patch[index++] = green(goalX + i, goalY + j);
    }

    private int green(int x, int y) {
        return x < 0 || x >= W || y < 0 || y >= H ? -1 : (pixels[y * W + x] >> 8) & 255;
    }

    private int difference(int x, int y) {
        int index = 0, sum = 0, count = 0;
        for (int j = -21; j <= 21; j += 3) {
            for (int i = -21; i <= 21; i += 3) {
                int original = patch[index++];
                int current = green(x + i, y + j);
                if (original < 0 || current < 0 || (Math.abs(i) < 17 && Math.abs(j) < 11)) continue;
                sum += Math.min(64, Math.abs(original - current));
                count++;
            }
        }
        return count >= 65 ? sum / count : 255;
    }

    boolean reachedCell() {
        if (!onMap || radius == 0) return false;
        // Resolve near-boundary taps against the snapped cell center.
        if (Math.abs(centerX - goalX) <= 8 && Math.abs(centerY - goalY) <= 5) return true;
        int stationary = difference(goalX, goalY);
        if (stationary < 8 || stationary == 255) return false;
        // Accept a panned target only when its surroundings moved with it.
        for (int j = -4; j <= 4; j++) {
            for (int i = -6; i <= 6; i++) {
                int shifted = difference(centerX + i, centerY + j);
                if (shifted < 22 && shifted * 4 < stationary * 3) return true;
            }
        }
        return false;
    }

    private int corner(int index, byte color, int inwardX, int inwardY) {
        int score = 0;
        for (int n = -3; n <= 3; n++) {
            int line = index + (Math.abs(n) * 3 / 2) * inwardX + (Math.abs(n) / 2) * inwardY * W
                    + n * (inwardY == 0 ? W : 1);
            int step = inwardX + inwardY * W;
            if (marks[line] == color || marks[line + step] == color || marks[line - step] == color) score++;
            if (marks[line - step * 3] == color) score--;
        }
        return score;
    }
}
