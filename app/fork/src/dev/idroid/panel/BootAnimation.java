// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;

/**
 * What the panel shows while iOS is not there yet, in place of iDroid's own picture
 * (app/fork/README.md): a cut tangelo, the app's icon, grows in, its wedges open one after
 * another, and it then turns slowly and glows for as long as it waits.
 *
 * The picture is a function of the time alone, drawn in its own units around its middle.
 */
final class BootAnimation {
    /** Seconds after which the picture is whole; from then on it only idles. */
    static final float INTRO = 1.6f;
    /** The picture's width and how far it reaches above and below the origin. */
    static final float WIDTH = 232, TOP = -116, BOTTOM = 116;

    private static final int RIND = 0xFFFF7A1A, PITH = 0xFFFFE9CC, FLESH = 0xFFFF9A3D;
    private static final int WEDGES = 8;
    private static final float RADIUS = 104, INSIDE = 91, WEDGE = 74, TIP = 21, CORNER = 9;  // the wedge's stroke rounds it
    private static final float GROWN = 0.5f, FIRST = 0.35f, EACH = 0.1f, OPENING = 0.45f;  // seconds
    private static final float TURN = 40, BREATH = 2.8f;  // seconds to a round, and to a breath

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path wedge = new Path();

    BootAnimation() {
        // The wedge that points up; the others are it, turned.
        double half = Math.PI / WEDGES * 0.70;
        float x = (float) (WEDGE * Math.sin(half)), y = (float) (-WEDGE * Math.cos(half));
        wedge.moveTo(0, -TIP);
        wedge.lineTo(-x, y);
        wedge.quadTo(0, (float) (-WEDGE / Math.cos(half)), x, y);
        wedge.close();
        paint.setStrokeJoin(Paint.Join.ROUND);
        paint.setStrokeWidth(CORNER);
    }

    /** Draws the picture at `t` seconds, its origin at (cx, cy), `unit` pixels to a unit. */
    void draw(Canvas c, float cx, float cy, float unit, float t) {
        float in = smooth(t / GROWN);
        float glow = t < INTRO ? 1 : 0.86f + 0.14f * (float) Math.cos(2 * Math.PI * (t - INTRO) / BREATH);
        c.save();
        c.translate(cx, cy);
        c.scale(unit * (0.8f + 0.2f * in), unit * (0.8f + 0.2f * in));
        paint.setStyle(Paint.Style.FILL);
        disc(c, RADIUS, RIND, in);
        disc(c, INSIDE, PITH, in);
        c.rotate(360 * t / TURN);
        paint.setStyle(Paint.Style.FILL_AND_STROKE);
        for (int i = 0; i < WEDGES; i++) {
            float open = smooth((t - FIRST - i * EACH) / OPENING);
            if (open > 0) {
                c.save();
                c.rotate(360f * i / WEDGES);
                c.scale(open, open);
                paint.setColor(FLESH);
                paint.setAlpha((int) (255 * open * glow));
                c.drawPath(wedge, paint);
                c.restore();
            }
        }
        c.restore();
    }

    private void disc(Canvas c, float radius, int color, float opacity) {
        paint.setColor(color);
        paint.setAlpha((int) (255 * opacity));
        c.drawCircle(0, 0, radius, paint);
    }

    /** From 0 to 1 with `u`, slow at both ends. */
    private static float smooth(float u) {
        float v = Math.max(0, Math.min(1, u));
        return v * v * (3 - 2 * v);
    }
}
