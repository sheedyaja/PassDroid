// SPDX-License-Identifier: GPL-3.0-or-later
package id.passport.keybar;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.inputmethodservice.InputMethodService;
import android.os.SystemClock;
import android.text.InputType;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;

/** A slim BlackBerry-style key bar: Shift, symbols and hide. Letters come from the Passport's real keys. */
public class KeyBar extends InputMethodService {
    static final int OFF = 0, ONCE = 1, LOCK = 2;
    static final String SHIFT = "shift", SYM = "sym", HIDE = "hide";
    static final String[] TEXT = {SHIFT, ".", ",", "?", "!", "'", "@", "-", SYM, HIDE};
    static final String[] EMAIL = {SHIFT, "@", ".", "_", "-", "+", ".com", SYM, HIDE};
    static final String[] URL = {SHIFT, "/", ".", ":", "-", "?", ".com", SYM, HIDE};
    static final String[][] SYMS = {
        {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
        {"@", "#", "$", "%", "&", "*", "-", "+", "(", ")"},
        {"!", "?", "\"", "'", ":", ";", "/", "\\", "_", "="},
        {"~", "`", "^", "|", "<", ">", "[", "]", "{", "}"}};

    Bar bar;
    int shift = OFF;
    boolean autoCap, symOpen;
    String[] row = TEXT;
    int swallowUp = -1;

    @Override public View onCreateInputView() { bar = new Bar(this); return bar; }
    @Override public boolean onEvaluateFullscreenMode() { return false; }
    @Override public boolean onEvaluateInputViewShown() { super.onEvaluateInputViewShown(); return true; }

    @Override public void onStartInputView(EditorInfo info, boolean restarting) {
        super.onStartInputView(info, restarting);
        int cls = info.inputType & InputType.TYPE_MASK_CLASS, var = info.inputType & InputType.TYPE_MASK_VARIATION;
        row = TEXT;
        if (cls == InputType.TYPE_CLASS_TEXT) {
            if (var == InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS || var == InputType.TYPE_TEXT_VARIATION_WEB_EMAIL_ADDRESS) row = EMAIL;
            else if (var == InputType.TYPE_TEXT_VARIATION_URI) row = URL;
        }
        if (!restarting) {
            shift = OFF;
            symOpen = cls == InputType.TYPE_CLASS_NUMBER || cls == InputType.TYPE_CLASS_PHONE || cls == InputType.TYPE_CLASS_DATETIME;
        }
        updateAutoCap();
        if (bar != null) bar.requestLayout();
    }

    @Override public void onUpdateSelection(int os, int oe, int ns, int ne, int cs, int ce) {
        super.onUpdateSelection(os, oe, ns, ne, cs, ce);
        updateAutoCap();
    }

    void updateAutoCap() {
        EditorInfo ei = getCurrentInputEditorInfo();
        InputConnection ic = getCurrentInputConnection();
        boolean on = false;
        if (ei != null && ic != null && (ei.inputType & InputType.TYPE_MASK_CLASS) == InputType.TYPE_CLASS_TEXT)
            on = ic.getCursorCapsMode(ei.inputType) != 0;
        if (on != autoCap) { autoCap = on; redraw(); }
    }

    void redraw() { if (bar != null) bar.invalidate(); }
    boolean upper() { return shift != OFF || autoCap; }

    /** Letters typed on the real keys: make them capitals when the bar's Shift (or auto-capitals) is on. */
    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (isInputViewShown() && code >= KeyEvent.KEYCODE_A && code <= KeyEvent.KEYCODE_Z && upper()
                && e.hasNoModifiers() && e.getRepeatCount() == 0) {
            InputConnection ic = getCurrentInputConnection();
            EditorInfo ei = getCurrentInputEditorInfo();
            if (ic != null && ei != null && (ei.inputType & InputType.TYPE_MASK_CLASS) != 0) {
                ic.commitText(String.valueOf((char) ('A' + code - KeyEvent.KEYCODE_A)), 1);
                swallowUp = code;
                if (shift == ONCE) shift = OFF;
                autoCap = false;
                redraw();
                return true;
            }
        }
        return super.onKeyDown(code, e);
    }

    @Override public boolean onKeyUp(int code, KeyEvent e) {
        if (code == swallowUp) { swallowUp = -1; return true; }
        return super.onKeyUp(code, e);
    }

    void type(String s) {
        InputConnection ic = getCurrentInputConnection();
        if (ic == null) return;
        EditorInfo ei = getCurrentInputEditorInfo();
        if (ei != null && (ei.inputType & InputType.TYPE_MASK_CLASS) == 0) {   // terminals and games want key presses
            KeyEvent[] ev = KeyCharacterMap.load(KeyCharacterMap.VIRTUAL_KEYBOARD).getEvents(s.toCharArray());
            if (ev != null) { for (KeyEvent k : ev) ic.sendKeyEvent(k); return; }
        }
        ic.commitText(s, 1);
    }

    long lastShift;
    void tap(String k) {
        if (k == SHIFT) {
            long now = SystemClock.uptimeMillis();
            if (now - lastShift < 350) { shift = LOCK; autoCap = false; }
            else if (shift != OFF) shift = OFF;
            else if (autoCap) autoCap = false;
            else shift = ONCE;
            lastShift = now;
            redraw();
        } else if (k == SYM) { symOpen = !symOpen; bar.requestLayout(); redraw(); }
        else if (k == HIDE) requestHideSelf(0);
        else type(k);
    }

    void hold(String k) {
        if (k == SHIFT) { shift = LOCK; redraw(); }
        else if (k == HIDE) ((InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE)).showInputMethodPicker();
    }

    class Bar extends View {
        final float d = getResources().getDisplayMetrics().density;
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        String down;
        int downRow, downCol;
        final Runnable longPress = new Runnable() {
            @Override public void run() { String k = down; if (k == SHIFT || k == HIDE) { down = null; invalidate(); hold(k); } }
        };

        Bar(Context c) { super(c); setBackgroundColor(0xff141414); }
        int rowH() { return Math.round(44 * d); }
        int rows() { return symOpen ? SYMS.length + 1 : 1; }
        String[] keys(int r) { return symOpen && r < SYMS.length ? SYMS[r] : row; }

        @Override protected void onMeasure(int w, int h) {
            setMeasuredDimension(MeasureSpec.getSize(w), rows() * rowH());
        }

        @Override protected void onDraw(Canvas c) {
            int h = rowH(), n = rows();
            p.setTextAlign(Paint.Align.CENTER);
            for (int r = 0; r < n; r++) {
                String[] ks = keys(r);
                float w = getWidth() / (float) ks.length;
                boolean main = r == n - 1;
                if (main && n > 1) { p.setColor(0xff3a3a3a); c.drawRect(0, r * h, getWidth(), r * h + d, p); }
                for (int i = 0; i < ks.length; i++) {
                    String k = ks[i];
                    float cx = (i + .5f) * w, cy = (r + .5f) * h;
                    boolean lit = k == SHIFT && upper() || k == SYM && symOpen;
                    if (down != null && r == downRow && i == downCol) {
                        p.setColor(0xff2f6fa8);
                        c.drawRoundRect(i * w + 2 * d, r * h + 3 * d, (i + 1) * w - 2 * d, (r + 1) * h - 3 * d, 4 * d, 4 * d, p);
                    }
                    p.setColor(lit ? 0xff35a7ff : 0xfff2f2f2);
                    if (k == SHIFT) drawShift(c, cx, cy, shift == LOCK);
                    else if (k == HIDE) drawHide(c, cx, cy);
                    else {
                        String s = k == SYM ? "?123" : k;
                        p.setStyle(Paint.Style.FILL);
                        p.setTextSize((s.length() > 1 ? 16 : 23) * d);
                        c.drawText(s, cx, cy - (p.ascent() + p.descent()) / 2, p);
                    }
                }
            }
        }

        void drawShift(Canvas c, float x, float y, boolean lock) {
            float s = 9 * d;
            p.setStyle(upper() ? Paint.Style.FILL : Paint.Style.STROKE);
            p.setStrokeWidth(2 * d);
            android.graphics.Path a = new android.graphics.Path();
            a.moveTo(x, y - s); a.lineTo(x + s, y); a.lineTo(x + s * .45f, y); a.lineTo(x + s * .45f, y + s * .75f);
            a.lineTo(x - s * .45f, y + s * .75f); a.lineTo(x - s * .45f, y); a.lineTo(x - s, y); a.close();
            c.drawPath(a, p);
            p.setStyle(Paint.Style.FILL);
            if (lock) c.drawRect(x - s * .6f, y + s, x + s * .6f, y + s + 2 * d, p);
        }

        void drawHide(Canvas c, float x, float y) {
            float s = 7 * d;
            p.setStrokeWidth(2.4f * d);
            c.drawLine(x - s, y - s / 2, x, y + s / 2, p);
            c.drawLine(x, y + s / 2, x + s, y - s / 2, p);
        }

        @Override public boolean onTouchEvent(MotionEvent e) {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    press(e.getX(), e.getY());
                    return true;
                case MotionEvent.ACTION_POINTER_DOWN:   // fast typing: finish the first key, start the next
                    release();
                    press(e.getX(e.getActionIndex()), e.getY(e.getActionIndex()));
                    return true;
                case MotionEvent.ACTION_UP:
                    release();
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    removeCallbacks(longPress); down = null; invalidate();
                    return true;
            }
            return true;
        }

        void press(float x, float y) {
            downRow = Math.max(0, Math.min(rows() - 1, (int) (y / rowH())));
            String[] ks = keys(downRow);
            downCol = Math.max(0, Math.min(ks.length - 1, (int) (x * ks.length / getWidth())));
            down = ks[downCol];
            removeCallbacks(longPress); postDelayed(longPress, 500);
            invalidate();
        }

        void release() {
            removeCallbacks(longPress);
            String k = down; down = null; invalidate();
            if (k != null) tap(k);
        }
    }
}
