// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;

/**
 * What the panel shows while iOS is not there yet, in place of iDroid's own picture
 * (app/fork/README.md). A tangelo drops in and bounces; a cut goes through it and juice
 * flies; it turns over, and on its cut side the wedges open one after another. It ends on
 * the app's icon. For as long as iOS is not there it rests on that, turns back into the whole
 * fruit and is cut again.
 *
 * The picture is a function of the time alone, drawn in its own units around its middle.
 */
final class BootAnimation {
    /** Seconds after which the story has been told. */
    static final float INTRO = 4.1f;
    /** The picture's width and how far it reaches above and below the origin. */
    static final float WIDTH = 232, TOP = -116, BOTTOM = 116;

    private static final int RIND = 0xFFFF7A1A, PITH = 0xFFFFE9CC, FLESH = 0xFFFF9A3D;
    private static final int SHINE = 0xFFFFB066, DIMPLE = 0xFFE5650C, LEAF = 0xFF4FA85A, STALK = 0xFF7A5230;

    // The story, in seconds.
    private static final float LAND = 0.45f, LEAF_GONE = 1.75f;       // it has dropped in; its leaf goes at the cut
    private static final float CROUCH = 1.25f;                        // it shrinks from what comes
    private static final float CUT = 1.55f, CUT_END = 1.72f;          // the cut goes through
    private static final float TURN = 1.85f, TURNED = 2.4f;           // it turns over, like a coin
    private static final float OPEN = 2.4f, EACH = 0.1f, OPENING = 0.4f;  // the wedges, one after another
    private static final float SPIN_END = 3.7f;                       // the slice has come to rest
    private static final float GLINT = 3.45f, GLINT_END = 4.0f;       // a light passes over it

    // While it waits: how long it rests on the icon, how long it takes to turn back, and where in
    // the story it goes on from, whole and at rest.
    private static final float REST = 2.5f, BACK = 0.6f, AGAIN = 1.15f;
    private static final float ROUND = REST + BACK + INTRO - AGAIN;

    private static final int WEDGES = 8, DROPS = 11;
    private static final float RADIUS = 104, INSIDE = 91, WEDGE = 74, TIP = 21, CORNER = 9;  // the wedge's stroke rounds it
    private static final float DROP_Y = -480;                         // where it falls from
    private static final float[] DIMPLES = {-38, 34, 3, 12, 62, 3.4f, 48, 30, 3, -66, -8, 2.6f, 22, -4, 2.6f, 60, -22, 2.6f, -14, 72, 2.6f};

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path wedge = new Path(), leaf = new Path(), face = new Path();

    BootAnimation() {
        // The wedge that points up; the others are it, turned.
        double half = Math.PI / WEDGES * 0.70;
        float x = (float) (WEDGE * Math.sin(half)), y = (float) (-WEDGE * Math.cos(half));
        wedge.moveTo(0, -TIP);
        wedge.lineTo(-x, y);
        wedge.quadTo(0, (float) (-WEDGE / Math.cos(half)), x, y);
        wedge.close();
        // The leaf, from the stalk to its point.
        leaf.moveTo(0, 0);
        leaf.quadTo(16, -34, 62, -30);
        leaf.quadTo(44, 6, 0, 0);
        leaf.close();
        face.addCircle(0, 0, INSIDE, Path.Direction.CW);
        fill.setStrokeJoin(Paint.Join.ROUND);
        fill.setStrokeWidth(CORNER);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
    }

    /**
     * How long the panel can wait before it draws the picture after the one at `t`, in
     * milliseconds: the first telling is as smooth as the screen, those after it have 60 pictures
     * a second and a rest hardly any, as the boot needs the processor more.
     */
    static long pause(float t) {
        if (t < INTRO) return 0;
        float left = REST - (t - INTRO) % ROUND;
        return left > 0 ? Math.max(12, Math.min(250, (long) (left * 1000))) : 12;
    }

    /** Draws the picture at `t` seconds, its origin at (cx, cy), `unit` pixels to a unit. */
    void draw(Canvas c, float cx, float cy, float unit, float t) {
        float back = 0;
        if (t >= INTRO) {
            float u = (t - INTRO) % ROUND;
            back = seg(u, REST, REST + BACK);
            t = u <= REST ? INTRO : AGAIN + Math.max(0, u - REST - BACK);
        }
        c.save();
        c.translate(cx, cy);
        c.scale(unit, unit);

        // On the ground it is squashed as it lands, crouches before the cut and jumps as it turns.
        float squash = 0.16f * ring(t - LAND, 5.5f, 15) + 0.07f * smooth(seg(t, CROUCH, CUT - 0.05f)) * (1 - smooth(seg(t, CUT, CUT_END)));
        boolean returning = back > 0 && back < 1;
        float turn = returning ? 1 - smooth(back) : smooth(seg(t, TURN, TURNED));
        float jump = -46 * sin(PI * (returning ? back : seg(t, TURN - 0.05f, TURNED + 0.1f)));
        float settle = 0.05f * ring(t - TURNED - 0.1f, 7, 16);
        c.save();
        c.translate(0, fall(t) + jump);
        c.scale(1 + squash + settle, 1 - squash - settle, 0, RADIUS);

        // A coin's turn: the whole fruit narrows to its edge, and the cut side widens from it.
        float width = cos(PI * turn);
        c.scale(Math.max(0.02f, Math.abs(width)), 1);
        if (width > 0) drawWhole(c, t); else drawSlice(c, returning ? INTRO : t);
        c.restore();

        drawCut(c, t);
        drawJuice(c, t);
        c.restore();
    }

    /** How far above its place it is: it falls, then two bounces, each lower. */
    private static float fall(float t) {
        if (t < LAND) return DROP_Y * (1 - (t / LAND) * (t / LAND));
        float first = seg(t, LAND, LAND + 0.38f), second = seg(t, LAND + 0.38f, LAND + 0.62f);
        if (first < 1) return -58 * 4 * first * (1 - first);
        return -15 * 4 * second * (1 - second);
    }

    /** The fruit before the cut: its rind with a shine and dimples, a stalk and a leaf. */
    private void drawWhole(Canvas c, float t) {
        float gone = smooth(seg(t, CUT_END, LEAF_GONE + 0.2f));
        if (gone < 1) {
            c.save();
            c.translate(70 * gone, -RADIUS + 5 - 60 * gone);
            c.rotate(7 * ring(t - LAND, 3, 13) + 100 * gone);
            line.setColor(STALK);
            line.setAlpha((int) (255 * (1 - gone)));
            line.setStrokeWidth(8);
            c.drawLine(0, 0, -3, -14, line);
            flat(LEAF, 1 - gone);
            c.translate(0, -7);
            c.drawPath(leaf, fill);
            c.restore();
        }
        flat(RIND, 1);
        c.drawCircle(0, 0, RADIUS, fill);
        flat(DIMPLE, 1);
        for (int i = 0; i < DIMPLES.length; i += 3) c.drawCircle(DIMPLES[i], DIMPLES[i + 1], DIMPLES[i + 2], fill);
        line.setColor(SHINE);
        line.setStrokeWidth(11);
        c.drawArc(-78, -78, 78, 78, 200, 42, false, line);
        c.drawArc(-78, -78, 78, 78, 254, 5, false, line);
    }

    /** The cut side, which comes to rest as the app's icon. */
    private void drawSlice(Canvas c, float t) {
        flat(RIND, 1);
        c.drawCircle(0, 0, RADIUS, fill);
        flat(PITH, 1);
        c.drawCircle(0, 0, INSIDE, fill);
        c.save();
        float left = 1 - seg(t, TURNED - 0.2f, SPIN_END);
        c.rotate(-200 * left * left * left);
        for (int i = 0; i < WEDGES; i++) {
            float u = seg(t, OPEN + i * EACH, OPEN + i * EACH + OPENING);
            if (u <= 0) continue;
            float open = backOut(u);
            c.save();
            c.rotate(360f * i / WEDGES);
            c.scale(open, open);
            fill.setStyle(Paint.Style.FILL_AND_STROKE);
            fill.setColor(FLESH);
            fill.setAlpha((int) (255 * Math.min(1, 3 * u)));
            c.drawPath(wedge, fill);
            c.restore();
        }
        c.restore();
        float glint = seg(t, GLINT, GLINT_END);
        if (glint > 0 && glint < 1) {
            c.save();
            c.clipPath(face);
            c.rotate(24);
            flat(0xFFFFFFFF, 0.38f * sin(PI * glint));
            float x = lerp(-150, 150, smooth(glint));
            c.drawRect(x - 17, -160, x + 17, 160, fill);
            c.restore();
        }
    }

    /** The cut: a light that runs through the fruit from corner to corner and is gone. */
    private void drawCut(Canvas c, float t) {
        if (t < CUT || t > CUT_END + 0.2f) return;
        float head = smooth(seg(t, CUT, CUT_END)), tail = smooth(seg(t, CUT + 0.08f, CUT_END + 0.2f));
        line.setColor(0xFFFFFFFF);
        line.setStrokeWidth(7 * (1 - tail) + 1);
        c.drawLine(lerp(-150, 150, tail), lerp(84, -84, tail), lerp(-150, 150, head), lerp(84, -84, head), line);
    }

    /** Drops of juice, thrown out all around by the cut, that fall and shrink away. */
    private void drawJuice(Canvas c, float t) {
        float dt = t - CUT - 0.08f;
        if (dt <= 0 || dt >= 0.95f) return;
        for (int i = 0; i < DROPS; i++) {
            float angle = PI * (1.08f + 0.84f * i / (DROPS - 1)), speed = 330 + 90 * ((i * 7) % 5) / 4f;
            float x = cos(angle) * (90 + speed * dt), y = sin(angle) * (90 + speed * dt) + 620 * dt * dt;
            float size = (7 + (i * 5) % 6) * (1 - dt / 0.95f);
            flat(i % 3 == 0 ? SHINE : FLESH, 1);
            c.drawCircle(x, y, size, fill);
        }
    }

    private void flat(int color, float opacity) {
        fill.setStyle(Paint.Style.FILL);
        fill.setColor(color);
        fill.setAlpha((int) (255 * opacity));
    }

    // ---- arithmetic ----

    private static final float PI = (float) Math.PI;

    private static float sin(float a) {
        return (float) Math.sin(a);
    }

    private static float cos(float a) {
        return (float) Math.cos(a);
    }

    private static float lerp(float a, float b, float u) {
        return a + (b - a) * u;
    }

    /** How far `t` is through [from, to], from 0 to 1. */
    private static float seg(float t, float from, float to) {
        return Math.max(0, Math.min(1, (t - from) / (to - from)));
    }

    /** From 0 to 1 with `u`, slow at both ends. */
    private static float smooth(float u) {
        return u * u * (3 - 2 * u);
    }

    /** Arrives fast, overshoots and settles. */
    private static float backOut(float u) {
        float v = u - 1;
        return 1 + v * v * (2.7f * v + 1.7f);
    }

    /** The swing a knock sets off, `dt` seconds after it: at its widest within a few frames, then dying away. */
    private static float ring(float dt, float damping, float speed) {
        return dt < 0 || dt > 1.2f ? 0 : Math.min(1, dt / 0.05f) * (float) Math.exp(-damping * dt) * cos(speed * dt);
    }
}
