package com.example.activecalldetection

import android.app.Activity
import android.app.AlertDialog
import android.app.Application
import android.content.Context
import android.media.AudioManager
import android.os.Bundle
import android.util.Log

class application: Application() {
    private val TAG = "Active Call"

    var activeDialog: AlertDialog? = null
    var isDialogShown = false
    private var currentActivity: Activity? = null

    private var isThreadRunning: Boolean = true
    private var monitoringThread: Thread? = null

    val audioManager: AudioManager by lazy {
        getSystemService(Context.AUDIO_SERVICE) as AudioManager
    }

    override fun onCreate() {
        super.onCreate()
        Log.i(TAG, "====================================================")
        Log.i(TAG, "APPLICATION STARTED: Initializing Raw Native Thread Loop")
        Log.i(TAG, "====================================================")

        registerActivityLifecycleCallbacks(object : ActivityLifecycleCallbacks {
            override fun onActivityResumed(activity: Activity) {
                currentActivity = activity
                evaluateDeviceState()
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
        startBackgroundThreadLoop()
    }

    private fun startBackgroundThreadLoop() {
        monitoringThread = Thread {
            while (isThreadRunning) {
                try {
                    evaluateDeviceState()
                    Thread.sleep(2000)
                } catch (e: InterruptedException) {
                    Log.e(TAG, "Call Detection background thread interrupted: ${e.message}")
                    break
                }
            }
        }.apply {
            name = "CallDetectionRawThread"
            isDaemon = true
            start()
        }
    }

    private fun evaluateDeviceState() {
        val currentMode = audioManager.mode
        val isMusicStreaming = audioManager.isMusicActive
        val isBluetoothScoOn = audioManager.isBluetoothScoOn

        Log.d(TAG, "Telemetry Tick -> Mode: ${getModeName(currentMode)} | MusicActive: $isMusicStreaming | BluetoothSCO: $isBluetoothScoOn")

        when (currentMode) {
            AudioManager.MODE_IN_COMMUNICATION -> {
                Log.w(TAG, " Intercept Match: VoIP Internet Call active.")
                showDialog("VoIP Call Detected", "Active Internet Voice/Video call detected.")
            }
            AudioManager.MODE_IN_CALL -> {
                Log.i(TAG, " Intercept Match: Carrier Cell Call active.")
                showDialog("Carrier Call Detected", "Standard Network Provider Cellular call detected.")
            }
            AudioManager.MODE_NORMAL -> {
                if (!isMusicStreaming && isBluetoothScoOn) {
                    Log.w(TAG, " Intercept Edge Match: Active audio routing anomaly caught.")
                    showDialog("Voice Stream Active", "Audio peripheral channel connection active.")
                } else {
                    dismissActiveDialog()
                }
            }
        }
    }

    private fun getModeName(mode: Int): String {
        return when (mode) {
            AudioManager.MODE_NORMAL -> "MODE_NORMAL (0)"
            AudioManager.MODE_RINGTONE -> "MODE_RINGTONE (1)"
            AudioManager.MODE_IN_CALL -> "MODE_IN_CALL (2)"
            AudioManager.MODE_IN_COMMUNICATION -> "MODE_IN_COMMUNICATION (3)"
            else -> "UNKNOWN_TRANSITIONAL_STATE"
        }
    }

    private fun showDialog(title: String, alertMessage: String) {
        if (isDialogShown) return

        currentActivity?.let { activity ->
            isDialogShown = true
            activity.runOnUiThread {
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
    }

    private fun dismissActiveDialog() {
        if (activeDialog != null) {
            currentActivity?.runOnUiThread {
                activeDialog?.dismiss()
                activeDialog = null
                isDialogShown = false
            }
        }
    }

    override fun onTerminate() {
        super.onTerminate()
        isThreadRunning = false
        monitoringThread?.interrupt()
    }
}