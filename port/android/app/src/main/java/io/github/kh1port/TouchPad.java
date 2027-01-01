package io.github.kh1port;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/** The on-screen controls, drawn over the game: the left stick, the d-pad (the command menu's), the four face buttons, the
 *  shoulders, Select and Start.  A finger on the free right half turns the camera, as the right stick.  Each finger keeps
 *  the control it went down on; on the face buttons it slides from one to the next, and between two presses both.  Sizes
 *  follow the screen's short side.  (The idea and the touch rules are 2Tombi2Decomp's port/android TouchPad.java, MIT,
 *  same author.) */
final class TouchPad extends View {
    /* include/platform/pad.h */
    private static final int SELECT = 0x1, START = 0x8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, L2 = 0x100, R2 = 0x200,
            L1 = 0x400, R1 = 0x800, TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000;
    interface Listener { void changed(int bits, int rx, int ry, int lx, int ly); }

    private static final int NONE = -1, STICK = 0, DPAD = 1, FACE = 2, CAMERA = 3, RECTS = 4;
    private static final int[] RECT_BITS = {L1, L2, R2, R1, SELECT, START};
    private static final String[] RECT_LABELS = {"L1", "L2", "R2", "R1", "SELECT", "START"};
    private static final int[] FACE_BITS = {TRIANGLE, CIRCLE, CROSS, SQUARE}, FACE_COLORS = {0xff3ddc97, 0xffff6b6b, 0xff7fb3ff, 0xffff8fd0};

    private Listener listener;
    private float u;                                    // a hundredth of the short side
    private float sx, sy, sr, dx, dy, dr, fx, fy, fo, fr; // stick, d-pad, face buttons: centre, radius
    private final RectF[] rects = new RectF[RECT_BITS.length];

    private static final int MAXP = 10;
    private final int[] pid = new int[MAXP], owner = new int[MAXP], held = new int[MAXP];
    private final float[] lastX = new float[MAXP], lastY = new float[MAXP];
    private int bits;
    private float lx, ly, cx, cy;                       // the sticks, -1 .. 1

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();

    TouchPad(Context c) {
        super(c);
        for (int i = 0; i < MAXP; i++) pid[i] = -1;
        for (int i = 0; i < rects.length; i++) rects[i] = new RectF();
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeJoin(Paint.Join.ROUND);
        text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(Typeface.DEFAULT_BOLD);
        setHapticFeedbackEnabled(true);
    }
    void setListener(Listener l) { listener = l; }
    void releaseAll() {
        for (int i = 0; i < MAXP; i++) { pid[i] = -1; held[i] = 0; }
        lx = ly = cx = cy = 0;
        update(false);
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        u = Math.min(w, h) / 100f;
        float m = 5 * u, sw = 15 * u, sh = 9 * u, gap = 2.5f * u, pw = 15 * u, ph = 6.5f * u;
        sr = 15 * u; sx = m + sr + 3 * u; sy = h - m - sr - 3 * u;
        dr = 10.5f * u; dx = m + dr; dy = m + sh + 3 * u + dr + 2 * u;
        fo = 12 * u; fr = 7.2f * u; fx = w - m - fo - fr; fy = h - m - fo - fr;
        rects[0].set(m, m, m + sw, m + sh);                              // L1
        rects[1].set(m + sw + gap, m, m + 2 * sw + gap, m + sh);         // L2
        rects[2].set(w - m - 2 * sw - gap, m, w - m - sw - gap, m + sh); // R2
        rects[3].set(w - m - sw, m, w - m, m + sh);                      // R1
        float mid = w / 2f;
        rects[4].set(mid - pw - gap, h - ph - 2 * u, mid - gap, h - 2 * u);
        rects[5].set(mid + gap, h - ph - 2 * u, mid + gap + pw, h - 2 * u);
    }

    // ---- input
    private static float dist(float x, float y, float a, float b) { return (float) Math.hypot(x - a, y - b); }
    private int ownerAt(float x, float y) {
        float pad = 2 * u;
        for (int i = 0; i < rects.length; i++) {
            RectF r = rects[i];
            if (x >= r.left - pad && x <= r.right + pad && y >= r.top - pad && y <= r.bottom + pad) return RECTS + i;
        }
        if (dist(x, y, dx, dy) < dr * 1.25f) return DPAD;
        if (dist(x, y, sx, sy) < sr * 1.7f) return STICK;
        if (dist(x, y, fx, fy) < fo + fr * 1.6f) return FACE;
        return x > getWidth() / 2f ? CAMERA : NONE;
    }
    private boolean owned(int o) { for (int i = 0; i < MAXP; i++) if (pid[i] >= 0 && owner[i] == o) return true; return false; }
    private void finger(int s, float x, float y) {
        held[s] = 0;
        switch (owner[s]) {
            case STICK: {
                float ax = (x - sx) / sr, ay = (y - sy) / sr, l = (float) Math.hypot(ax, ay);
                lx = l > 1 ? ax / l : ax;
                ly = l > 1 ? ay / l : ay;
                break;
            }
            case CAMERA:        // the way the finger went since the last event, as a tilt that fades (cameraStep)
                cx = clamp(cx + (x - lastX[s]) / (7 * u));
                cy = clamp(cy + (y - lastY[s]) / (7 * u));
                break;
            case DPAD: {
                float ax = x - dx, ay = y - dy;
                if (Math.hypot(ax, ay) < dr * 0.2f) break;
                int k = (int) Math.floor((Math.toDegrees(Math.atan2(-ay, ax)) + 360 + 22.5) / 45) % 8;
                held[s] = new int[]{RIGHT, UP | RIGHT, UP, UP | LEFT, LEFT, DOWN | LEFT, DOWN, DOWN | RIGHT}[k];
                break;
            }
            case FACE: {
                if (dist(x, y, fx, fy) > fo + fr * 2.6f) break;
                int b1 = 0, b2 = 0;
                float d1 = 1e9f, d2 = 1e9f;
                for (int i = 0; i < 4; i++) {
                    float d = dist(x, y, faceX(i), faceY(i));
                    if (d < d1) { d2 = d1; b2 = b1; d1 = d; b1 = i; } else if (d < d2) { d2 = d; b2 = i; }
                }
                held[s] = FACE_BITS[b1];
                if ((b1 + b2) % 2 == 1 && d2 < d1 * 1.22f && d2 < fr * 1.45f) held[s] |= FACE_BITS[b2];
                break;
            }
            case NONE: break;
            default: held[s] = RECT_BITS[owner[s] - RECTS];
        }
        lastX[s] = x;
        lastY[s] = y;
    }
    private float faceX(int i) { return fx + (i == 1 ? fo : i == 3 ? -fo : 0); }
    private float faceY(int i) { return fy + (i == 0 ? -fo : i == 2 ? fo : 0); }
    private static float clamp(float v) { return Math.max(-1, Math.min(1, v)); }

    private final Runnable cameraStep = new Runnable() { @Override public void run() {
        cx *= 0.8f;
        cy *= 0.8f;
        if (Math.abs(cx) < 0.05f) cx = 0;
        if (Math.abs(cy) < 0.05f) cy = 0;
        update(false);
    } };

    @Override public boolean onTouchEvent(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int k = e.getActionIndex(), s = slot(-1);
                if (s < 0) break;
                int o = ownerAt(e.getX(k), e.getY(k));
                if ((o == STICK || o == CAMERA) && owned(o)) o = NONE;
                pid[s] = e.getPointerId(k);
                owner[s] = o;
                lastX[s] = e.getX(k);
                lastY[s] = e.getY(k);
                finger(s, e.getX(k), e.getY(k));
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int k = 0; k < e.getPointerCount(); k++) {
                    int s = slot(e.getPointerId(k));
                    if (s >= 0) finger(s, e.getX(k), e.getY(k));
                }
                break;
            case MotionEvent.ACTION_POINTER_UP: {
                int s = slot(e.getPointerId(e.getActionIndex()));
                if (s >= 0) { if (owner[s] == STICK) lx = ly = 0; pid[s] = -1; held[s] = 0; }
                break;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < MAXP; i++) { pid[i] = -1; held[i] = 0; }
                lx = ly = 0;
                break;
            default: return true;
        }
        update(true);
        return true;
    }
    private int slot(int id) { for (int i = 0; i < MAXP; i++) if (pid[i] == id) return i; return -1; }

    private static int tilt(float v) { return Math.max(0, Math.min(255, 128 + Math.round(v * 127))); }
    private void update(boolean haptic) {
        int b = 0;
        for (int i = 0; i < MAXP; i++) if (pid[i] >= 0) b |= held[i];
        if (haptic && (b & ~bits) != 0) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        bits = b;
        if (listener != null) listener.changed(b, tilt(cx), tilt(cy), tilt(lx), tilt(ly));
        removeCallbacks(cameraStep);
        if (cx != 0 || cy != 0) postDelayed(cameraStep, 16);
        invalidate();
    }

    // ---- drawing
    private static int alpha(int color, int a) { return color & 0xffffff | a << 24; }
    private void disc(Canvas c, float x, float y, float r, boolean on) {
        fill.setColor(on ? 0x90ffffff : 0x38101a33);
        c.drawCircle(x, y, r, fill);
        line.setColor(0x80ffffff);
        line.setStrokeWidth(0.5f * u);
        c.drawCircle(x, y, r, line);
    }
    @Override protected void onDraw(Canvas c) {
        disc(c, sx, sy, sr, false);
        disc(c, sx + lx * sr * 0.55f, sy + ly * sr * 0.55f, sr * 0.45f, lx != 0 || ly != 0);
        // the d-pad: a cross of four arms
        float w = dr * 0.34f;
        path.reset();
        path.addRoundRect(new RectF(dx - dr, dy - w, dx + dr, dy + w), u, u, Path.Direction.CW);
        Path up = new Path();
        up.addRoundRect(new RectF(dx - w, dy - dr, dx + w, dy + dr), u, u, Path.Direction.CW);
        path.op(up, Path.Op.UNION);
        fill.setColor(0x38101a33);
        c.drawPath(path, fill);
        c.drawPath(path, line);
        fill.setColor(0x90ffffff);
        float k = dr * 0.67f;
        if ((bits & UP) != 0) c.drawCircle(dx, dy - k, w * 0.8f, fill);
        if ((bits & DOWN) != 0) c.drawCircle(dx, dy + k, w * 0.8f, fill);
        if ((bits & LEFT) != 0) c.drawCircle(dx - k, dy, w * 0.8f, fill);
        if ((bits & RIGHT) != 0) c.drawCircle(dx + k, dy, w * 0.8f, fill);
        for (int i = 0; i < 4; i++) {
            float x = faceX(i), y = faceY(i), s = fr * 0.42f;
            disc(c, x, y, fr, (bits & FACE_BITS[i]) != 0);
            line.setColor(alpha(FACE_COLORS[i], 0xd0));
            line.setStrokeWidth(0.9f * u);
            path.reset();
            if (i == 0) { path.moveTo(x, y - s * 1.1f); path.lineTo(x + s * 1.1f, y + s * 0.8f); path.lineTo(x - s * 1.1f, y + s * 0.8f); path.close(); }
            else if (i == 1) path.addCircle(x, y, s, Path.Direction.CW);
            else if (i == 2) { path.moveTo(x - s, y - s); path.lineTo(x + s, y + s); path.moveTo(x + s, y - s); path.lineTo(x - s, y + s); }
            else path.addRect(x - s * 0.9f, y - s * 0.9f, x + s * 0.9f, y + s * 0.9f, Path.Direction.CW);
            c.drawPath(path, line);
        }
        for (int i = 0; i < rects.length; i++) {
            RectF r = rects[i];
            boolean on = (bits & RECT_BITS[i]) != 0;
            fill.setColor(on ? 0x90ffffff : 0x38101a33);
            c.drawRoundRect(r, 2 * u, 2 * u, fill);
            line.setColor(0x80ffffff);
            line.setStrokeWidth(0.5f * u);
            c.drawRoundRect(r, 2 * u, 2 * u, line);
            text.setColor(on ? 0xff101a33 : 0xc0ffffff);
            text.setTextSize(i < 4 ? 4.2f * u : 3 * u);
            c.drawText(RECT_LABELS[i], r.centerX(), r.centerY() - (text.ascent() + text.descent()) / 2, text);
        }
    }
}
