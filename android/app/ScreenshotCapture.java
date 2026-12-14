package com.prey.staticrecomp;

import android.app.Activity;
import android.content.ContentValues;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.MediaActionSound;
import android.net.Uri;
import android.provider.MediaStore;
import android.view.View;
import android.widget.Toast;
import java.io.FilterOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.zip.CRC32;

/** Encoding and gallery I/O never run on the renderer or the activity thread. */
final class ScreenshotCapture {
    private static final ExecutorService io = Executors.newSingleThreadExecutor(r -> new Thread(r,"PreyScreenshot"));
    private static native boolean nativeRequest();
    private static native void nativeActive(boolean active);
    private static native void nativeComplete(int id, boolean success);
    private static volatile Activity activity;
    private static volatile boolean active;
    private static MediaActionSound shutter;
    private static View noticeView;
    private static Activity noticeActivity;
    private static void removeNotice() {
        if(noticeView!=null)try{noticeActivity.getWindowManager().removeViewImmediate(noticeView);}catch(RuntimeException ignored){}
        noticeView=null;noticeActivity=null;
    }
    static void active(Activity a, boolean value) {
        activity=a; active=value; nativeActive(value);
        if(!value)removeNotice();
        if(value && shutter==null){shutter=new MediaActionSound();shutter.load(MediaActionSound.SHUTTER_CLICK);}
    }
    static void destroy(Activity a) {
        if(activity==a){active=false;activity=null;nativeActive(false);removeNotice();if(shutter!=null){shutter.release();shutter=null;}}
    }
    static void request() { if(active)nativeRequest(); }
    static void awaitIdle() {
        try { io.submit(() -> {}).get(2, java.util.concurrent.TimeUnit.SECONDS); }
        catch(Exception error) { android.util.Log.w("PreyScreenshot","Export did not drain before exit",error); }
    }
    static String label() { return text(0); }
    private static String text(int index) {
        String lang=Locale.getDefault().getLanguage();
        if(activity!=null)lang=com.prey.staticrecomp.launcher.Launch.language(activity);
        String[][] words={
            {"Screenshot","Saved to Pictures/Prey","Could not save screenshot","Open","Share"},
            {"Снимок экрана","Сохранено в Pictures/Prey","Не удалось сохранить снимок","Открыть","Поделиться"},
            {"Bildschirmfoto","In Pictures/Prey gespeichert","Bildschirmfoto konnte nicht gespeichert werden","Öffnen","Teilen"},
            {"Zrzut ekranu","Zapisano w Pictures/Prey","Nie udało się zapisać zrzutu ekranu","Otwórz","Udostępnij"}};
        return words[lang.equals("ru")?1:lang.equals("de")?2:lang.equals("pl")?3:0][index];
    }
    static String filename(String edition, long now, int id) {
        return "Prey_"+("whiplash".equals(edition)?"Mooncrash":"Base")+"_"+
            new SimpleDateFormat("yyyyMMdd_HHmmss_SSS",Locale.ROOT).format(new Date(now))+"_"+Integer.toUnsignedString(id)+".png";
    }
    static boolean receive(int id, byte[] bytes, int w, int h, int channels, String edition, String metadata) {
        Activity target=activity;
        if(!active||target==null||target.isDestroyed()||target.isFinishing())return false;
        io.execute(() -> save(target,id,bytes,w,h,channels,edition,metadata));return true;
    }
    private static void save(Activity target,int id,byte[] bytes,int w,int h,int channels,String edition,String metadata) {
        Uri uri=null; Bitmap bitmap=null; boolean success=false;
        try {
            if(channels==0)bitmap=BitmapFactory.decodeByteArray(bytes,0,bytes.length);
            else {
                if(w<=0||h<=0||w>16384||h>16384||(channels!=3&&channels!=4)||(long)w*h*channels!=bytes.length)throw new IllegalArgumentException("Invalid image dimensions");
                bitmap=Bitmap.createBitmap(w,h,Bitmap.Config.ARGB_8888);
                if(channels==3){int[] row=new int[w];for(int y=0;y<h;++y){for(int x=0;x<w;++x){int p=(y*w+x)*3;row[x]=0xff000000|((bytes[p]&255)<<16)|((bytes[p+1]&255)<<8)|(bytes[p+2]&255);}bitmap.setPixels(row,0,w,0,y,w,1);}}
                else bitmap.copyPixelsFromBuffer(ByteBuffer.wrap(bytes));
            }
            if(bitmap==null)throw new IllegalArgumentException("Unsupported image");
            String build=target.getPackageManager().getPackageInfo(target.getPackageName(),0).versionName;
            byte[] description=("Description\0Prey; edition="+edition+"; build="+build+"; "+metadata).getBytes(StandardCharsets.ISO_8859_1);
            byte[] type="tEXt".getBytes(StandardCharsets.US_ASCII);CRC32 crc=new CRC32();crc.update(type);crc.update(description);
            ByteBuffer chunk=ByteBuffer.allocate(description.length+12);chunk.putInt(description.length).put(type).put(description).putInt((int)crc.getValue());
            ContentValues values=new ContentValues();values.put(MediaStore.Images.Media.DISPLAY_NAME,filename(edition,System.currentTimeMillis(),id));
            values.put(MediaStore.Images.Media.MIME_TYPE,"image/png");values.put(MediaStore.Images.Media.RELATIVE_PATH,"Pictures/Prey");values.put(MediaStore.Images.Media.IS_PENDING,1);
            uri=target.getContentResolver().insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI,values);
            if(uri==null)throw new java.io.IOException("MediaStore insert failed");
            try(OutputStream out=target.getContentResolver().openOutputStream(uri)) {
                if(out==null)throw new java.io.IOException("MediaStore open failed");
                // Insert metadata after signature/IHDR as the encoder streams to MediaStore.
                if(!bitmap.compress(Bitmap.CompressFormat.PNG,100,new PngMetadataStream(out,chunk.array())))
                    throw new IOException("PNG encoding failed");
            }
            values.clear();values.put(MediaStore.Images.Media.IS_PENDING,0);
            if(target.getContentResolver().update(uri,values,null,null)!=1)throw new java.io.IOException("MediaStore publish failed");
            success=true;Uri saved=uri;
            target.runOnUiThread(() -> {
                if(!active||activity!=target||target.isDestroyed())return;
                Toast.makeText(target,text(1),Toast.LENGTH_LONG).show();
                if(shutter!=null)shutter.play(MediaActionSound.SHUTTER_CLICK);
                View flash=new View(target);flash.setBackgroundColor(0x99ffffff);
                android.view.ViewGroup root=(android.view.ViewGroup)target.getWindow().getDecorView();
                root.addView(flash,new android.view.ViewGroup.LayoutParams(-1,-1));
                flash.animate().alpha(0).setDuration(120).withEndAction(() -> root.removeView(flash)).start();
                // A separate touchable panel is above the full-screen gameplay panel.
                removeNotice();
                android.widget.LinearLayout notice=new android.widget.LinearLayout(target);notice.setPadding(16,8,16,8);notice.setBackgroundColor(0xee182028);
                for(int action=3;action<=4;++action){final int which=action;android.widget.Button button=new android.widget.Button(target);button.setText(text(action));notice.addView(button);
                    button.setOnClickListener(v -> {try{Intent intent=new Intent(which==3?Intent.ACTION_VIEW:Intent.ACTION_SEND);
                        if(which==3)intent.setDataAndType(saved,"image/png");else intent.setType("image/png").putExtra(Intent.EXTRA_STREAM,saved);
                        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);target.startActivity(Intent.createChooser(intent,text(which)));}catch(RuntimeException ignored){}if(noticeView==notice)removeNotice();});}
                android.view.WindowManager.LayoutParams panel=new android.view.WindowManager.LayoutParams(-2,-2,
                    android.view.WindowManager.LayoutParams.TYPE_APPLICATION_PANEL,
                    android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE|android.view.WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
                    android.graphics.PixelFormat.TRANSLUCENT);
                panel.gravity=android.view.Gravity.TOP|android.view.Gravity.CENTER_HORIZONTAL;
                panel.token=target.getWindow().getDecorView().getWindowToken();
                target.getWindowManager().addView(notice,panel);noticeView=notice;noticeActivity=target;
                notice.postDelayed(() -> {if(noticeView==notice)removeNotice();},8000);
            });
        } catch(Exception | OutOfMemoryError error) {
            android.util.Log.e("PreyScreenshot","Save failed",error);
            if(uri!=null)try{target.getContentResolver().delete(uri,null,null);}catch(RuntimeException ignored){}
            target.runOnUiThread(() -> {if(active&&activity==target)Toast.makeText(target,text(2),Toast.LENGTH_LONG).show();});
        } finally {if(bitmap!=null)bitmap.recycle();nativeComplete(id,success);}
    }
    private static final class PngMetadataStream extends FilterOutputStream {
        private final byte[] metadata;
        private int header;
        PngMetadataStream(OutputStream out,byte[] metadata){super(out);this.metadata=metadata;}
        @Override public void write(int value)throws IOException {byte[] one={(byte)value};write(one,0,1);}
        @Override public void write(byte[] data,int offset,int length)throws IOException {
            if(header<33){int n=Math.min(33-header,length);out.write(data,offset,n);header+=n;offset+=n;length-=n;if(header==33)out.write(metadata);}
            if(length>0)out.write(data,offset,length);
        }
    }
}
