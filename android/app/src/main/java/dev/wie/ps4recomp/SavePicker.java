package dev.wie.ps4recomp;

import android.content.Context;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;

/** One modal per native list generation. The game owns all save I/O. */
final class SavePicker extends FrameLayout {
    private static native long pending();
    private static native byte[][] snapshot(long generation);
    private static native boolean choose(long generation, int index, boolean overwrite);

    private static final int WHITE = HudTheme.TEXT;
    private static final int CYAN = HudTheme.CYAN;
    private static final int GOLD = HudTheme.GOLD;
    private static final int MATCH = LayoutParams.MATCH_PARENT, WRAP = LayoutParams.WRAP_CONTENT;

    static final class Slot {
        final int index;
        final long time;
        final boolean fresh;
        final String title, details;

        Slot(byte[][] rows, int i) {
            index = i;
            int offset = 1 + i * 3;
            fresh = rows[offset] == null;
            time = fresh ? 0 : Long.parseLong(text(rows[offset]));
            title = fresh ? "新建存档" : text(rows[offset + 1]).replaceAll("\\s+", " ");
            // The first four lines contain route, funds, turns and SR points.
            // Keep the original game text and omit the long ace pilot field.
            String[] fields = fresh ? new String[0] : text(rows[offset + 2]).split("\\R+");
            StringBuilder summary = new StringBuilder();
            for (int j = 0; j < Math.min(4, fields.length); ++j) {
                if (j != 0) summary.append("     ");
                summary.append(fields[j].replace("●", "").trim());
            }
            details = fresh ? "保留现有记录" : summary.toString();
        }

        private static String text(byte[] bytes) {
            return new String(bytes, StandardCharsets.UTF_8).trim();
        }
    }

    static Slot[] sorted(byte[][] rows) {
        Slot[] result = new Slot[(rows.length - 1) / 3];
        for (int i = 0; i < result.length; i++) result[i] = new Slot(rows, i);
        Arrays.sort(result, (a, b) -> a.fresh == b.fresh
                ? Long.compare(b.time, a.time) : a.fresh ? -1 : 1);
        return result;
    }

    private final SimpleDateFormat date = new SimpleDateFormat("yyyy-MM-dd  HH:mm:ss", Locale.ROOT);
    private final LinearLayout panel, list;
    private final ScrollView scroll;
    private final TextView heading, counter, cancel, accept, warning;
    private long generation;
    private Slot[] slots;
    private boolean saving, confirming, overwrite;
    private int selected, direction;
    private final Runnable enter, leave;

    SavePicker(Context context, Runnable enter, Runnable leave) {
        super(context);
        this.enter = enter;
        this.leave = leave;
        setVisibility(GONE);
        setClickable(true);
        setBackgroundColor(0xb3091226);
        panel = new LinearLayout(context);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(20), dp(12), dp(20), dp(16));
        panel.setBackground(plate(HudTheme.PLATE_TOP, HudTheme.PLATE_MID,
                HudTheme.PLATE_BOTTOM, HudTheme.BORDER, false));
        addView(panel, new LayoutParams(MATCH, MATCH, Gravity.CENTER));

        LinearLayout head = line();
        heading = label("", 22, WHITE, true);
        counter = label("", 14, HudTheme.TEXT_MUTED, false);
        head.addView(heading, weighted());
        head.addView(counter);
        panel.addView(head, MATCH, dp(46));

        scroll = new ScrollView(context);
        scroll.setVerticalScrollBarEnabled(true);
        list = new LinearLayout(context);
        list.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(list, MATCH, WRAP);
        panel.addView(scroll, new LinearLayout.LayoutParams(MATCH, 0, 1));
        warning = label("", 18, WHITE, false);
        warning.setGravity(Gravity.CENTER);
        panel.addView(warning, new LinearLayout.LayoutParams(MATCH, 0, 1));

        LinearLayout footer = line();
        footer.setGravity(Gravity.CENTER_VERTICAL | Gravity.END);
        cancel = label("返回", 16, WHITE, true);
        accept = label("", 16, WHITE, true);
        cancel.setGravity(Gravity.CENTER);
        accept.setGravity(Gravity.CENTER);
        cancel.setOnClickListener(v -> back());
        accept.setOnClickListener(v -> activate(true));
        footer.addView(cancel, dp(116), dp(46));
        footer.addView(new View(context), dp(12), 1);
        footer.addView(accept, dp(140), dp(46));
        panel.addView(footer, MATCH, dp(58));
    }

    @Override protected void onMeasure(int width, int height) {
        LayoutParams lp = (LayoutParams)panel.getLayoutParams();
        lp.width = Math.min(dp(744), MeasureSpec.getSize(width) - dp(32));
        int count = slots == null ? 0 : slots.length;
        int heightDp = confirming || count == 0 ? 326 : 146 + Math.min(5, count) * 80;
        lp.height = Math.min(dp(heightDp), MeasureSpec.getSize(height) - dp(24));
        super.onMeasure(width, height);
    }

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private HudPlateDrawable plate(int top, int mid, int bottom, int stroke, boolean accent) {
        HudPlateDrawable d = new HudPlateDrawable(dp(HudTheme.CHAMFER_DP));
        d.setPalette(top, mid, bottom, stroke, accent ? CYAN : HudTheme.ICE);
        return d;
    }

    private LinearLayout line() {
        LinearLayout layout = new LinearLayout(getContext());
        layout.setGravity(Gravity.CENTER_VERTICAL);
        return layout;
    }

    private LinearLayout.LayoutParams weighted() {
        return new LinearLayout.LayoutParams(0, WRAP, 1);
    }

    private TextView label(String text, int size, int color, boolean bold) {
        TextView v = new TextView(getContext());
        v.setText(text);
        v.setTextColor(color);
        v.setTextSize(size);
        v.setTypeface(bold ? HudTheme.TYPEFACE_BOLD : HudTheme.TYPEFACE);
        float density = getResources().getDisplayMetrics().density;
        v.setShadowLayer(1.5f * density, 0f, density, HudTheme.TEXT_SHADOW);
        return v;
    }

    boolean active() { return generation != 0; }

    void sync() {
        long id = pending();
        if (generation == id) return;
        if (active()) hide();
        if (id == 0) return;
        byte[][] rows = snapshot(id);
        if (rows == null) return;
        enter.run();
        generation = id;
        saving = rows[0][0] == 1;
        slots = sorted(rows);
        selected = 0;
        confirming = overwrite = false;
        for (int i = 0; i < slots.length; i++) {
            if (!saving && slots[i].index == (rows[0][1] & 255)) selected = i;
            addSlot(i);
        }
        refresh();
        setVisibility(VISIBLE);
        scroll.post(this::reveal);
    }

    private String timestamp(Slot s) {
        return s.time <= 0 ? "" : date.format(new Date(s.time * 1000));
    }

    private void addSlot(int i) {
        Slot slot = slots[i];
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(LinearLayout.VERTICAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(18), dp(9), dp(18), dp(9));
        LinearLayout line = line();
        TextView title = label(slot.title, 17, slot.fresh ? GOLD : WHITE, true);
        title.setSingleLine();
        title.setEllipsize(TextUtils.TruncateAt.END);
        line.addView(title, weighted());
        line.addView(label(slot.fresh ? "＋" : timestamp(slot), 14,
                slot.fresh ? GOLD : HudTheme.TEXT_MUTED, false));
        row.addView(line, MATCH, WRAP);
        TextView note = label(slot.details, 13, HudTheme.TEXT_MUTED, false);
        note.setMaxLines(2);
        note.setEllipsize(TextUtils.TruncateAt.END);
        note.setPadding(0, dp(4), 0, 0);
        row.addView(note, MATCH, WRAP);
        row.setMinimumHeight(dp(73));
        row.setOnClickListener(v -> {
            if (confirming || !active()) return;
            if (selected == i) activate(false);
            else select(i);
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(MATCH, WRAP);
        lp.bottomMargin = dp(6);
        list.addView(row, lp);
    }

    private void styleRow(int i) {
        list.getChildAt(i).setBackground(i == selected
                ? plate(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                        CYAN, true)
                : plate(HudTheme.PLATE_SOFT_TOP, HudTheme.PLATE_SOFT_MID,
                        HudTheme.PLATE_SOFT_BOTTOM, HudTheme.BORDER_SOFT, false));
    }

    private void select(int i) {
        int previous = selected;
        selected = i;
        styleRow(previous);
        styleRow(i);
        updateActions();
        reveal();
    }

    private void reveal() {
        if (!active() || confirming || slots.length == 0) return;
        View row = list.getChildAt(selected);
        int offset = scroll.getScrollY();
        if (row.getTop() < offset) scroll.scrollTo(0, row.getTop());
        else if (row.getBottom() > offset + scroll.getHeight())
            scroll.scrollTo(0, row.getBottom() - scroll.getHeight());
    }

    private void refresh() {
        heading.setText(confirming ? "覆盖存档" : saving ? "保存游戏" : "读取存档");
        int count = slots.length - (slots.length > 0 && slots[0].fresh ? 1 : 0);
        counter.setText(confirming ? "" : count + " 条存档");
        boolean showList = !confirming && slots.length > 0;
        scroll.setVisibility(showList ? VISIBLE : GONE);
        warning.setVisibility(showList ? GONE : VISIBLE);
        if (confirming) {
            Slot slot = slots[selected];
            warning.setText(slot.title + "     " + timestamp(slot) + "\n\n确定覆盖这条存档？原来的进度将无法恢复。");
        } else if (slots.length == 0) {
            warning.setText(saving ? "没有可用的保存位置" : "暂无可读取的存档");
        }
        for (int i = 0; i < slots.length; i++) styleRow(i);
        updateActions();
        requestLayout();
    }

    private void updateActions() {
        cancel.setText(confirming ? "取消" : "返回");
        cancel.setBackground(confirming && !overwrite
                ? plate(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                        CYAN, true)
                : plate(HudTheme.PLATE_SOFT_TOP, HudTheme.PLATE_SOFT_MID,
                        HudTheme.PLATE_SOFT_BOTTOM, HudTheme.BORDER_SOFT, false));
        accept.setVisibility(slots.length == 0 ? GONE : VISIBLE);
        if (slots.length == 0) return;
        accept.setText(!saving ? "读取" : confirming ? "确认覆盖" : slots[selected].fresh ? "新建存档" : "覆盖…");
        accept.setBackground(!confirming
                ? plate(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                        CYAN, false)
                : plate(HudTheme.DANGER_TOP, HudTheme.DANGER_MID, HudTheme.DANGER_BOTTOM,
                        overwrite ? GOLD : HudTheme.DANGER, overwrite));
    }

    private void activate(boolean tappedButton) {
        if (!active()) return;
        if (slots.length == 0 || (confirming && !overwrite && !tappedButton)) {
            back();
        } else if (saving && !slots[selected].fresh && !confirming) {
            confirming = true;
            overwrite = false;
            refresh();
        } else {
            finish(slots[selected].index, confirming);
        }
    }

    void back() {
        if (confirming) {
            confirming = false;
            refresh();
            scroll.post(this::reveal);
        } else finish(-1, false);
    }

    private void finish(int index, boolean confirmed) {
        if (active() && choose(generation, index, confirmed)) hide();
    }

    private void hide() {
        generation = 0;
        direction = 0;
        setVisibility(GONE);
        list.removeAllViews();
        scroll.scrollTo(0, 0);
        slots = null;
        leave.run();
    }

    private void move(int delta) {
        if (confirming) {
            overwrite = delta > 0;
            updateActions();
        } else if (slots.length > 0) {
            select(Math.max(0, Math.min(slots.length - 1, selected + delta)));
        }
    }

    boolean key(KeyEvent event) {
        int code = event.getKeyCode();
        if (code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN)
            return false;
        if (event.getAction() != KeyEvent.ACTION_DOWN) return true;
        switch (code) {
            case KeyEvent.KEYCODE_DPAD_UP:
            case KeyEvent.KEYCODE_DPAD_LEFT: move(-1); break;
            case KeyEvent.KEYCODE_DPAD_DOWN:
            case KeyEvent.KEYCODE_DPAD_RIGHT: move(1); break;
            case KeyEvent.KEYCODE_BUTTON_B:
            case KeyEvent.KEYCODE_DPAD_CENTER:
            case KeyEvent.KEYCODE_ENTER:
                if (event.getRepeatCount() == 0) activate(false);
                break;
            case KeyEvent.KEYCODE_BUTTON_A:
            case KeyEvent.KEYCODE_BACK:
            case KeyEvent.KEYCODE_ESCAPE:
                if (event.getRepeatCount() == 0) back();
                break;
        }
        return true;
    }

    void motion(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK)) return;
        float value = e.getAxisValue(confirming ? MotionEvent.AXIS_HAT_X : MotionEvent.AXIS_HAT_Y);
        if (Math.abs(value) < .5f) value = e.getAxisValue(confirming ? MotionEvent.AXIS_X : MotionEvent.AXIS_Y);
        int next = value < -.55f ? -1 : value > .55f ? 1 : 0;
        if (next != 0 && next != direction) move(next);
        direction = next;
    }
}
