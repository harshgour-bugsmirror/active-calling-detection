package com.example.activecalldetection

import android.app.Activity
import android.app.AlertDialog
import android.app.Application
import android.content.Context
import android.os.Bundle

class application : Application() {

    private var currentActivity: Activity? = null
    private var activeDialog: AlertDialog? = null
    private var isDialogShown = false
    external fun checkBridge(context: Context)
    private external fun triggerSingleScan()
    private external fun stopNativeScanner()

    override fun attachBaseContext(base: Context?) {
        System.loadLibrary("native-lib")
        super.attachBaseContext(base)
    }

    override fun onCreate() {
        super.onCreate()

        checkBridge(this)

        registerActivityLifecycleCallbacks(object : ActivityLifecycleCallbacks {
            override fun onActivityResumed(activity: Activity) {
                currentActivity = activity
                triggerSingleScan()
            }

            override fun onActivityPaused(activity: Activity) {
                dismissActiveDialog()
                currentActivity = null
            }

            override fun onActivityCreated(activity: Activity, savedInstanceState: Bundle?) {}
            override fun onActivityStarted(activity: Activity) {}
            override fun onActivityStopped(activity: Activity) {}
            override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {}
            override fun onActivityDestroyed(activity: Activity) {}
        })
    }

    fun onScannerEvent(action: String, title: String, message: String) {
        currentActivity?.runOnUiThread {
            when (action) {
                "SHOW_DIALOG" -> showDialog(title, message)
                "DISMISS_DIALOG" -> dismissActiveDialog()
            }
        }
    }

    private fun showDialog(title: String, alertMessage: String) {
        if (isDialogShown) return

        currentActivity?.let { activity ->
            isDialogShown = true
            activeDialog = AlertDialog.Builder(activity)
                .setTitle(title)
                .setMessage(alertMessage)
                .setCancelable(false)
                .setPositiveButton("OK") { _, _ ->
                    isDialogShown = false
                    activeDialog = null
                }
                .show()
        }
    }

    private fun dismissActiveDialog() {
        if (activeDialog != null) {
            activeDialog?.dismiss()
            activeDialog = null
            isDialogShown = false
        }
    }

    override fun onTerminate() {
        stopNativeScanner()
        super.onTerminate()
    }
}