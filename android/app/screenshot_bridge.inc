/* first_frame_app is stable for the process; Java copies pixels before this returns. */
__attribute__((visibility("default"))) int prey_android_screenshot(uint32_t id,const unsigned char *data,size_t bytes,unsigned w,unsigned h,unsigned channels,const char *edition,const char *metadata) {
    struct android_app *app=first_frame_app;JNIEnv *env=NULL;int attached=0,ok=0;
    if(!app||!app->activity||(!data&&bytes)||bytes>128*1024*1024)return 0;
    JavaVM *vm=app->activity->vm;jint status=(*vm)->GetEnv(vm,(void**)&env,JNI_VERSION_1_6);
    if(status==JNI_EDETACHED){if((*vm)->AttachCurrentThread(vm,&env,NULL)!=JNI_OK)return 0;attached=1;}
    else if(status!=JNI_OK)return 0;
    jclass cls=NULL;jbyteArray pixels=NULL;jstring ed=NULL,meta=NULL;jmethodID method=NULL;
    cls=(*env)->GetObjectClass(env,app->activity->clazz);
    if(!cls||(*env)->ExceptionCheck(env))goto cleanup;
    method=(*env)->GetMethodID(env,cls,"receiveScreenshot","(I[BIIILjava/lang/String;Ljava/lang/String;)Z");
    if(!method||(*env)->ExceptionCheck(env))goto cleanup;
    pixels=(*env)->NewByteArray(env,(jsize)bytes);
    if(!pixels||(*env)->ExceptionCheck(env))goto cleanup;
    ed=(*env)->NewStringUTF(env,edition);
    if(!ed||(*env)->ExceptionCheck(env))goto cleanup;
    meta=(*env)->NewStringUTF(env,metadata);
    if(!meta||(*env)->ExceptionCheck(env))goto cleanup;
    if(bytes)(*env)->SetByteArrayRegion(env,pixels,0,(jsize)bytes,(const jbyte*)data);
    if((*env)->ExceptionCheck(env))goto cleanup;
    ok=(*env)->CallBooleanMethod(env,app->activity->clazz,method,(jint)id,pixels,(jint)w,(jint)h,(jint)channels,ed,meta)==JNI_TRUE;
cleanup:
    if((*env)->ExceptionCheck(env)){(*env)->ExceptionClear(env);ok=0;}
    if(pixels)(*env)->DeleteLocalRef(env,pixels);if(ed)(*env)->DeleteLocalRef(env,ed);if(meta)(*env)->DeleteLocalRef(env,meta);if(cls)(*env)->DeleteLocalRef(env,cls);
    if(attached)(*vm)->DetachCurrentThread(vm);return ok;
}
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_ScreenshotCapture_nativeRequest(JNIEnv *env,jclass cls) {return prey_screenshot_request()?JNI_TRUE:JNI_FALSE;}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_ScreenshotCapture_nativeActive(JNIEnv *env,jclass cls,jboolean active) {prey_screenshot_active(active==JNI_TRUE);}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_ScreenshotCapture_nativeComplete(JNIEnv *env,jclass cls,jint id,jboolean success) {prey_screenshot_complete((uint32_t)id,success==JNI_TRUE);}
