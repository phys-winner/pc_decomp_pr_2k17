package com.prey.staticrecomp;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;

/**
 * Vector icons for the touch controls (UT3's TouchIcons with Prey's actions), drawn in a 24x24
 * design box centred on the control. Plain strokes and fills: no bitmaps, no language.
 */
final class TouchIcons {
    private TouchIcons() {}
    static final int FIRE = 1, ALT = 2, JUMP = 3, DUCK = 4, USE = 5, RELOAD = 6, SPRINT = 7, WEAPON = 8,
        MORE = 9, PAUSE = 10, TAB = 11, LEAN_LEFT = 12, LEAN_RIGHT = 13, FLASHLIGHT = 14, SCOPE = 15,
        INVENTORY = 16, MAP = 17, SAVE = 18, LOAD = 19, SETTINGS = 20, LAYOUT = 21, CLOSE = 22, CAMERA = 23, LAST = 23;
    /** The controls' fill colour, also used to cut details out of filled icons. */
    static final int BUTTON_RGB = 0x12161C;
    // UI thread only; created on the first draw.
    private static Path path;
    private static RectF oval;

    /**
     * Draws icon at (cx,cy); size is the side of the 24-unit design box. The paint's style, stroke,
     * cap, join and colour are restored afterwards.
     */
    static boolean draw(Canvas canvas, Paint paint, int icon, float cx, float cy, float size, int color) {
        if (icon < FIRE || icon > LAST || !(size > 0)) return false;
        if (path == null) { path = new Path(); oval = new RectF(); }
        Paint.Style style = paint.getStyle();
        float stroke = paint.getStrokeWidth();
        Paint.Cap cap = paint.getStrokeCap();
        Paint.Join join = paint.getStrokeJoin();
        int previous = paint.getColor();
        float s = size / 24f;
        canvas.save();
        canvas.translate(cx - 12 * s, cy - 12 * s);
        canvas.scale(s, s);
        paint.setColor(color);
        paint.setStrokeWidth(2f); paint.setStrokeCap(Paint.Cap.ROUND); paint.setStrokeJoin(Paint.Join.ROUND);
        paint.setStyle(Paint.Style.STROKE);
        switch (icon) {
        case CAMERA: canvas.drawRoundRect(2, 6, 22, 21, 2, 2, paint); canvas.drawCircle(12, 13.5f, 4, paint);
            line(canvas,paint,7,6,9,3);line(canvas,paint,9,3,15,3);line(canvas,paint,15,3,17,6);break;
        case FIRE: bullet(canvas, paint); break;
        case ALT: crosshair(canvas, paint); break;
        case JUMP: arrowUp(canvas, paint, 12, 18, 4); line(canvas, paint, 5, 21.5f, 19, 21.5f); break;
        case DUCK: arrowDown(canvas, paint, 12, 2.5f, 15); line(canvas, paint, 5, 21, 19, 21); break;
        case USE: hand(canvas, paint); break;
        case RELOAD: reload(canvas, paint); break;
        case SPRINT: chevron(canvas, paint, 12, 5, true); chevron(canvas, paint, 12, 11.5f, true);
            chevron(canvas, paint, 12, 18, true); break;
        case WEAPON: rifle(canvas, paint); break;
        case MORE: fill(paint); for (int i = 0; i < 3; ++i) canvas.drawCircle(5.5f + 6.5f * i, 12, 2.2f, paint); break;
        case PAUSE: fill(paint); canvas.drawRect(6.5f, 5, 10, 19, paint); canvas.drawRect(14, 5, 17.5f, 19, paint); break;
        case TAB: line(canvas, paint, 3, 12, 17, 12); path.reset(); path.moveTo(12.5f, 7.5f); path.lineTo(17, 12);
            path.lineTo(12.5f, 16.5f); canvas.drawPath(path, paint); line(canvas, paint, 20.5f, 6, 20.5f, 18); break;
        case LEAN_LEFT: lean(canvas, paint); break;
        case LEAN_RIGHT: canvas.scale(-1, 1, 12, 12); lean(canvas, paint); break;
        case FLASHLIGHT: flashlight(canvas, paint); break;
        case SCOPE: eye(canvas, paint); break;
        case INVENTORY: backpack(canvas, paint); break;
        case MAP: map(canvas, paint); break;
        case SAVE: floppy(canvas, paint); break;
        case LOAD: load(canvas, paint); break;
        case SETTINGS: gear(canvas, paint); break;
        case LAYOUT: layout(canvas, paint); break;
        case CLOSE: line(canvas, paint, 6, 6, 18, 18); line(canvas, paint, 18, 6, 6, 18); break;
        default: break;
        }
        canvas.restore();
        paint.setStyle(style); paint.setStrokeWidth(stroke); paint.setStrokeCap(cap); paint.setStrokeJoin(join);
        paint.setColor(previous);
        return true;
    }
    private static void fill(Paint paint) { paint.setStyle(Paint.Style.FILL); }
    private static void line(Canvas c, Paint p, float x0, float y0, float x1, float y1) { c.drawLine(x0, y0, x1, y1, p); }
    private static void bullet(Canvas c, Paint p) {
        fill(p);
        path.reset();
        path.moveTo(8.5f, 21); path.lineTo(8.5f, 10.5f);
        path.cubicTo(8.5f, 6.5f, 10, 3.5f, 12, 2);
        path.cubicTo(14, 3.5f, 15.5f, 6.5f, 15.5f, 10.5f);
        path.lineTo(15.5f, 21); path.close();
        c.drawPath(path, p);
        // The case mouth in the button colour, a gap rather than a line lost on black.
        int color = p.getColor();
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(1.4f); p.setColor((color & 0xFF000000) | BUTTON_RGB);
        c.drawLine(8.5f, 16.5f, 15.5f, 16.5f, p);
        p.setColor(color); p.setStrokeWidth(2f);
    }
    private static void crosshair(Canvas c, Paint p) {
        c.drawCircle(12, 12, 7, p);
        line(c, p, 12, 1.5f, 12, 6); line(c, p, 12, 18, 12, 22.5f);
        line(c, p, 1.5f, 12, 6, 12); line(c, p, 18, 12, 22.5f, 12);
        fill(p); c.drawCircle(12, 12, 1.8f, p);
    }
    private static void arrowUp(Canvas c, Paint p, float x, float bottom, float top) {
        line(c, p, x, bottom, x, top);
        path.reset(); path.moveTo(x - 6, top + 6); path.lineTo(x, top); path.lineTo(x + 6, top + 6);
        c.drawPath(path, p);
    }
    private static void arrowDown(Canvas c, Paint p, float x, float top, float bottom) {
        line(c, p, x, top, x, bottom);
        path.reset(); path.moveTo(x - 6, bottom - 6); path.lineTo(x, bottom); path.lineTo(x + 6, bottom - 6);
        c.drawPath(path, p);
    }
    private static void chevron(Canvas c, Paint p, float x, float y, boolean up) {
        p.setStrokeWidth(2.4f);
        path.reset();
        if (up) { path.moveTo(x - 7, y + 5); path.lineTo(x, y); path.lineTo(x + 7, y + 5); }
        else { path.moveTo(x - 7, y - 5); path.lineTo(x, y); path.lineTo(x + 7, y - 5); }
        c.drawPath(path, p);
        p.setStrokeWidth(2f);
    }
    /** An open hand: the usual interaction sign. */
    private static void hand(Canvas c, Paint p) {
        p.setStrokeWidth(2.6f);
        line(c, p, 9, 13, 9, 5.5f);
        line(c, p, 12.2f, 13, 12.2f, 3.5f);
        line(c, p, 15.4f, 13, 15.4f, 4.5f);
        line(c, p, 18.4f, 14, 18.4f, 7.5f);
        line(c, p, 8.5f, 16.5f, 4.5f, 12);
        p.setStrokeWidth(2f);
        fill(p);
        oval.set(7.5f, 11.5f, 19.8f, 22); c.drawRoundRect(oval, 4.5f, 4.5f, p);
    }
    /** A circular arrow. */
    private static void reload(Canvas c, Paint p) {
        oval.set(4.5f, 4.5f, 19.5f, 19.5f);
        c.drawArc(oval, -30, 290, false, p);
        path.reset(); path.moveTo(20.6f, 3.4f); path.lineTo(19.3f, 8.6f); path.lineTo(14.2f, 7.3f);
        c.drawPath(path, p);
    }
    /** A rifle pointing right: receiver, barrel, magazine and grip. */
    private static void rifle(Canvas c, Paint p) {
        fill(p);
        oval.set(2, 8.5f, 16.5f, 13.5f); c.drawRoundRect(oval, 1.6f, 1.6f, p);
        c.drawRect(16, 9.6f, 22, 11.6f, p);
        path.reset(); path.moveTo(5, 13); path.lineTo(3.8f, 19); path.lineTo(7.4f, 19); path.lineTo(8.6f, 13); path.close();
        c.drawPath(path, p);
        path.reset(); path.moveTo(10.6f, 13); path.lineTo(11.4f, 18.5f); path.lineTo(14, 18); path.lineTo(13.6f, 13); path.close();
        c.drawPath(path, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(1.6f);
        line(c, p, 6, 6.2f, 13, 6.2f);
        p.setStrokeWidth(2f);
    }
    /** A figure leaning left, with the direction. */
    private static void lean(Canvas c, Paint p) {
        line(c, p, 15, 21.5f, 11.5f, 10.5f);
        c.drawCircle(10.4f, 6.4f, 2.6f, p);
        line(c, p, 12.8f, 14.5f, 18, 12.5f);
        path.reset(); path.moveTo(6.5f, 8.5f); path.lineTo(3, 12.5f); path.lineTo(6.5f, 16.5f);
        c.drawPath(path, p);
    }
    private static void flashlight(Canvas c, Paint p) {
        fill(p);
        oval.set(2, 9.5f, 11, 14.5f); c.drawRoundRect(oval, 1.2f, 1.2f, p);
        path.reset(); path.moveTo(11, 8.5f); path.lineTo(15, 6.5f); path.lineTo(15, 17.5f); path.lineTo(11, 15.5f); path.close();
        c.drawPath(path, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(1.8f);
        line(c, p, 17.5f, 12, 22, 12); line(c, p, 17.5f, 8, 21.5f, 5.5f); line(c, p, 17.5f, 16, 21.5f, 18.5f);
        p.setStrokeWidth(2f);
    }
    private static void eye(Canvas c, Paint p) {
        path.reset(); path.moveTo(2, 12); path.quadTo(12, 2.5f, 22, 12); path.quadTo(12, 21.5f, 2, 12); path.close();
        c.drawPath(path, p);
        c.drawCircle(12, 12, 3.6f, p);
        fill(p); c.drawCircle(12, 12, 1.5f, p);
    }
    private static void backpack(Canvas c, Paint p) {
        oval.set(5, 6.5f, 19, 21.5f); c.drawRoundRect(oval, 3.5f, 3.5f, p);
        oval.set(9, 2.5f, 15, 8.5f); c.drawRoundRect(oval, 2.4f, 2.4f, p);
        oval.set(8.5f, 13.5f, 15.5f, 18.5f); c.drawRoundRect(oval, 1.2f, 1.2f, p);
    }
    private static void map(Canvas c, Paint p) {
        path.reset();
        path.moveTo(3, 6); path.lineTo(9, 3.5f); path.lineTo(15, 6); path.lineTo(21, 3.5f);
        path.lineTo(21, 18); path.lineTo(15, 20.5f); path.lineTo(9, 18); path.lineTo(3, 20.5f); path.close();
        c.drawPath(path, p);
        line(c, p, 9, 3.5f, 9, 18); line(c, p, 15, 6, 15, 20.5f);
    }
    private static void floppy(Canvas c, Paint p) {
        path.reset(); path.moveTo(3.5f, 3.5f); path.lineTo(17, 3.5f); path.lineTo(20.5f, 7); path.lineTo(20.5f, 20.5f);
        path.lineTo(3.5f, 20.5f); path.close();
        c.drawPath(path, p);
        oval.set(7.5f, 3.5f, 15.5f, 9); c.drawRect(oval, p);
        fill(p); oval.set(7, 13, 17, 20.5f); c.drawRect(oval, p);
    }
    /** A tray with an arrow out of it. */
    private static void load(Canvas c, Paint p) {
        path.reset(); path.moveTo(3.5f, 14); path.lineTo(3.5f, 20.5f); path.lineTo(20.5f, 20.5f); path.lineTo(20.5f, 14);
        c.drawPath(path, p);
        arrowUp(c, p, 12, 16.5f, 3);
    }
    private static void gear(Canvas c, Paint p) {
        path.reset();
        for (int i = 0; i < 16; ++i) {
            double a = Math.PI * 2 * i / 16 - Math.PI / 16;
            float r = i % 2 == 0 ? 10 : 7.6f;
            double b = a + Math.PI * 2 / 16;
            float x0 = 12 + (float)Math.cos(a) * r, y0 = 12 + (float)Math.sin(a) * r;
            float x1 = 12 + (float)Math.cos(b) * r, y1 = 12 + (float)Math.sin(b) * r;
            if (i == 0) path.moveTo(x0, y0); else path.lineTo(x0, y0);
            path.lineTo(x1, y1);
        }
        path.close();
        c.drawPath(path, p);
        c.drawCircle(12, 12, 3.2f, p);
    }
    /** A screen with two controls on it. */
    private static void layout(Canvas c, Paint p) {
        oval.set(2, 5, 22, 19); c.drawRoundRect(oval, 2.5f, 2.5f, p);
        fill(p); c.drawCircle(7.5f, 14, 2.4f, p); c.drawCircle(16.5f, 13, 3, p); c.drawCircle(18, 8.5f, 1.4f, p);
    }
}
