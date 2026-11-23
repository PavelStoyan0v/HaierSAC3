package com.haier.aqualink

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.graphics.Typeface
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.Uri
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.InputType
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import android.widget.Toast
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Callable
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger

class MainActivity : Activity() {
    companion object {
        private const val PREFS = "aqualink_prefs"
        private const val KEY_LAN_URL = "lan_url"
        private const val KEY_REMOTE_URL = "remote_url"
        private const val KEY_MAGIC_HOST = "magic_host"
        private const val SETUP_URL = "http://192.168.4.1"
        private const val DEFAULT_LAN_URL = "http://aqualink.local"
        private const val DEFAULT_TAILSCALE_HOST = "aqualink"
        private const val FILE_CHOOSER_REQ = 1001
        private const val SERVICE_TYPE = "_http._tcp."
    }

    private data class Candidate(val url: String, val label: String, val timeoutMs: Int)
    private data class Hit(val url: String, val label: String)

    private lateinit var webView: WebView
    private lateinit var statusText: TextView
    private lateinit var progressBar: ProgressBar
    private lateinit var offlineBox: LinearLayout
    private lateinit var offlineDetail: TextView

    private val mainHandler = Handler(Looper.getMainLooper())
    private val ioExecutor = Executors.newCachedThreadPool()
    private val connectGen = AtomicInteger(0)
    private var fileCallback: ValueCallback<Array<Uri>>? = null
    private var activeUrl: String? = null
    private var nsdManager: NsdManager? = null
    private var discoveryListener: NsdManager.DiscoveryListener? = null
    private var multicastLock: WifiManager.MulticastLock? = null
    private val discovering = AtomicBoolean(false)

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.parseColor("#F2F5F8"))
            fitsSystemWindows = true
        }

        // Compact native connection bar
        val bar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(Color.parseColor("#0F2433"))
            setPadding(dp(14), dp(8), dp(10), dp(8))
        }

        statusText = TextView(this).apply {
            text = "Searching for AquaLink…"
            setTextColor(Color.parseColor("#CFE6FF"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            typeface = Typeface.DEFAULT_BOLD
            layoutParams = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
        }
        bar.addView(statusText)

        bar.addView(makeBarButton("Reload") {
            if (webView.visibility == View.VISIBLE && activeUrl != null) {
                webView.reload()
            } else {
                autoConnect()
            }
        })
        bar.addView(makeBarButton("Connect") {
            showConnectionDialog()
        })
        root.addView(bar)

        progressBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
            isIndeterminate = true
            visibility = View.GONE
            layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(3))
        }
        root.addView(progressBar)

        // Offline / discovery fallback card
        offlineBox = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            setPadding(dp(24), dp(40), dp(24), dp(24))
            visibility = View.GONE
            layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        }
        offlineBox.addView(TextView(this).apply {
            text = "Haier AquaLink"
            setTextColor(Color.parseColor("#005BAA"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 26f)
            typeface = Typeface.DEFAULT_BOLD
            gravity = Gravity.CENTER
        })
        offlineDetail = TextView(this).apply {
            text = "Controller not found on this network yet."
            setTextColor(Color.parseColor("#5A7182"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            gravity = Gravity.CENTER
            setPadding(0, dp(10), 0, dp(22))
        }
        offlineBox.addView(offlineDetail)
        offlineBox.addView(makeActionButton("Retry Auto-Connect", "#005BAA") { autoConnect() })
        offlineBox.addView(makeActionButton("Open via Tailscale (${magicHost()})", "#0F7A5A") {
            loadTarget("http://${magicHost()}", "Tailscale")
        })
        offlineBox.addView(makeActionButton("Open Setup Wi-Fi (192.168.4.1)", "#1468A8") {
            loadTarget(SETUP_URL, "Setup AP")
        })
        offlineBox.addView(makeActionButton("Manual Address", "#475C6C") {
            showConnectionDialog()
        })
        root.addView(offlineBox)

        // Full-screen WebView
        webView = WebView(this).apply {
            layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f)
            settings.javaScriptEnabled = true
            settings.domStorageEnabled = true
            settings.cacheMode = WebSettings.LOAD_DEFAULT
            settings.mixedContentMode = WebSettings.MIXED_CONTENT_ALWAYS_ALLOW
            webViewClient = object : WebViewClient() {
                override fun onPageFinished(view: WebView?, url: String?) {
                    progressBar.visibility = View.GONE
                }

                override fun onReceivedError(
                    view: WebView?,
                    request: WebResourceRequest?,
                    error: WebResourceError?
                ) {
                    if (request?.isForMainFrame == true) {
                        progressBar.visibility = View.GONE
                        showOffline("Could not reach ${activeUrl ?: "controller"}.\nCheck Wi-Fi or Tailscale, then tap Retry Auto-Connect.")
                    }
                }
            }
            webChromeClient = object : WebChromeClient() {
                override fun onShowFileChooser(
                    webView: WebView?,
                    filePathCallback: ValueCallback<Array<Uri>>?,
                    fileChooserParams: FileChooserParams?
                ): Boolean {
                    fileCallback?.onReceiveValue(null)
                    fileCallback = filePathCallback
                    val intent = Intent(Intent.ACTION_GET_CONTENT).apply {
                        addCategory(Intent.CATEGORY_OPENABLE)
                        type = "*/*"
                    }
                    return try {
                        @Suppress("DEPRECATION")
                        startActivityForResult(Intent.createChooser(intent, "Select firmware .bin"), FILE_CHOOSER_REQ)
                        true
                    } catch (_: Exception) {
                        fileCallback = null
                        false
                    }
                }
            }
            setDownloadListener { url, _, _, _, _ ->
                try {
                    startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
                } catch (_: Exception) {
                    Toast.makeText(this@MainActivity, "Download link: $url", Toast.LENGTH_SHORT).show()
                }
            }
        }
        root.addView(webView)
        setContentView(root)

        autoConnect()
    }

    @Suppress("DEPRECATION")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == FILE_CHOOSER_REQ) {
            val result = if (resultCode == RESULT_OK && data?.data != null) arrayOf(data.data!!) else null
            fileCallback?.onReceiveValue(result)
            fileCallback = null
        }
    }

    @Suppress("DEPRECATION")
    override fun onBackPressed() {
        if (webView.visibility == View.VISIBLE && webView.canGoBack()) {
            webView.goBack()
        } else {
            super.onBackPressed()
        }
    }

    override fun onDestroy() {
        connectGen.incrementAndGet()
        stopNsd()
        ioExecutor.shutdownNow()
        super.onDestroy()
    }

    private fun prefs() = getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    private fun magicHost(): String =
        prefs().getString(KEY_MAGIC_HOST, DEFAULT_TAILSCALE_HOST)
            ?.trim()
            ?.takeIf { it.isNotEmpty() }
            ?: DEFAULT_TAILSCALE_HOST

    private fun normalizeUrl(raw: String): String {
        val trimmed = raw.trim().trimEnd('/')
        if (trimmed.isEmpty()) return ""
        return if (trimmed.startsWith("http://") || trimmed.startsWith("https://")) trimmed else "http://$trimmed"
    }

    private fun networkTransports(): Pair<Boolean, Boolean> {
        val cm = getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
            ?: return Pair(true, false)
        var onWifi = false
        var onVpn = false
        @Suppress("DEPRECATION")
        for (net in cm.allNetworks) {
            val caps = cm.getNetworkCapabilities(net) ?: continue
            if (caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) onWifi = true
            if (caps.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) onVpn = true
        }
        return Pair(onWifi, onVpn)
    }

    private fun probeInfo(baseUrl: String, timeoutMs: Int = 1500): Boolean {
        if (baseUrl.isEmpty()) return false
        return try {
            val conn = (URL("$baseUrl/api/info").openConnection() as HttpURLConnection).apply {
                connectTimeout = timeoutMs
                readTimeout = timeoutMs
                requestMethod = "GET"
            }
            val code = conn.responseCode
            val body = if (code == 200) conn.inputStream.bufferedReader().readText() else ""
            conn.disconnect()
            if (code == 200 && body.contains("\"hostname\"")) {
                try {
                    val host = JSONObject(body).optString("hostname", "").trim()
                    if (host.isNotEmpty() && !host.contains(" ")) {
                        prefs().edit().putString(KEY_MAGIC_HOST, host).apply()
                    }
                } catch (_: Exception) {}
                true
            } else {
                false
            }
        } catch (_: Exception) {
            false
        }
    }

    private fun probeBatch(candidates: List<Candidate>, maxWaitMs: Long): Hit? {
        if (candidates.isEmpty()) return null
        val futures = candidates.map { c ->
            c to ioExecutor.submit(Callable { probeInfo(c.url, c.timeoutMs) })
        }
        val deadline = System.currentTimeMillis() + maxWaitMs
        for ((c, future) in futures) {
            val remaining = (deadline - System.currentTimeMillis()).coerceAtLeast(100)
            val ok = try {
                future.get(remaining, TimeUnit.MILLISECONDS)
            } catch (_: Exception) {
                false
            }
            if (ok) {
                futures.forEach { it.second.cancel(true) }
                return Hit(c.url, c.label)
            }
        }
        return null
    }

    private fun autoConnect() {
        val gen = connectGen.incrementAndGet()
        stopNsd()
        progressBar.visibility = View.VISIBLE
        statusText.text = "Searching for AquaLink…"
        offlineBox.visibility = View.GONE

        val savedLan = prefs().getString(KEY_LAN_URL, "") ?: ""
        val savedRemote = prefs().getString(KEY_REMOTE_URL, "") ?: ""
        val magicUrl = "http://${magicHost()}"
        val (onWifi, onVpn) = networkTransports()

        ioExecutor.execute {
            // 1. Fast parallel local LAN / Setup AP check when on Wi-Fi
            if (onWifi) {
                val localCandidates = buildList {
                    add(Candidate(SETUP_URL, "Setup AP", 800))
                    if (savedLan.isNotEmpty() && savedLan != SETUP_URL) {
                        add(Candidate(savedLan, "LAN", 1300))
                    }
                    if (DEFAULT_LAN_URL != savedLan) {
                        add(Candidate(DEFAULT_LAN_URL, "LAN", 1300))
                    }
                }
                val localHit = probeBatch(localCandidates, 1600)
                if (localHit != null && connectGen.get() == gen) {
                    mainHandler.post { loadTarget(localHit.url, localHit.label) }
                    return@execute
                }
            }

            // 2. Automatic Tailscale MagicDNS + saved remote check
            val remoteCandidates = buildList {
                if (savedRemote.isNotEmpty()) {
                    add(Candidate(savedRemote, "Tailscale", 3800))
                }
                if (magicUrl != savedRemote) {
                    add(Candidate(magicUrl, "Tailscale", 3800))
                }
            }
            val tryTailscaleNow = onVpn || !onWifi || savedRemote.isNotEmpty()
            if (tryTailscaleNow && connectGen.get() == gen) {
                mainHandler.post {
                    if (connectGen.get() == gen) statusText.text = "Connecting via Tailscale…"
                }
                var remoteHit = probeBatch(remoteCandidates, 4200)
                // Cold on-demand WireGuard handshake over DERP can take a moment on mobile data; retry once.
                if (remoteHit == null && (!onWifi || onVpn) && connectGen.get() == gen) {
                    remoteHit = probeBatch(remoteCandidates, 3000)
                }
                if (remoteHit != null && connectGen.get() == gen) {
                    mainHandler.post { loadTarget(remoteHit.url, remoteHit.label) }
                    return@execute
                }
            }

            // 3. On Wi-Fi: fall back to mDNS discovery (handles router DHCP IP changes)
            if (onWifi && connectGen.get() == gen) {
                mainHandler.post {
                    if (connectGen.get() == gen) startNsdDiscovery(gen, !tryTailscaleNow, magicUrl)
                }
            } else if (connectGen.get() == gen) {
                mainHandler.post {
                    if (connectGen.get() == gen) {
                        showOffline("Could not reach AquaLink over Tailscale (${magicHost()}).\nMake sure Tailscale is enabled on your phone and the controller is online.")
                    }
                }
            }
        }
    }

    private fun startNsdDiscovery(gen: Int, fallbackMagicDns: Boolean, magicUrl: String) {
        statusText.text = "Scanning Wi-Fi (mDNS)…"
        try {
            val wifi = applicationContext.getSystemService(Context.WIFI_SERVICE) as? WifiManager
            multicastLock = wifi?.createMulticastLock("aqualink_mdns")?.apply {
                setReferenceCounted(true)
                acquire()
            }
            nsdManager = getSystemService(Context.NSD_SERVICE) as NsdManager
            val found = AtomicBoolean(false)
            val listener = object : NsdManager.DiscoveryListener {
                override fun onDiscoveryStarted(regType: String) {}
                override fun onServiceFound(service: NsdServiceInfo) {
                    val name = service.serviceName.lowercase()
                    if (!name.contains("aqualink") && !name.contains("haier")) return
                    @Suppress("DEPRECATION")
                    nsdManager?.resolveService(service, object : NsdManager.ResolveListener {
                        override fun onResolveFailed(info: NsdServiceInfo, code: Int) {}
                        override fun onServiceResolved(info: NsdServiceInfo) {
                            @Suppress("DEPRECATION")
                            val host = info.host?.hostAddress ?: return
                            val port = info.port
                            val url = if (port == 80) "http://$host" else "http://$host:$port"
                            if (found.compareAndSet(false, true) && connectGen.get() == gen) {
                                prefs().edit().putString(KEY_LAN_URL, url).apply()
                                mainHandler.post {
                                    stopNsd()
                                    if (connectGen.get() == gen) loadTarget(url, "LAN")
                                }
                            }
                        }
                    })
                }
                override fun onServiceLost(service: NsdServiceInfo) {}
                override fun onDiscoveryStopped(serviceType: String) {}
                override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) { stopNsd() }
                override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) { stopNsd() }
            }
            discoveryListener = listener
            discovering.set(true)
            nsdManager?.discoverServices(SERVICE_TYPE, NsdManager.PROTOCOL_DNS_SD, listener)

            mainHandler.postDelayed({
                if (!found.get() && discovering.get() && connectGen.get() == gen) {
                    stopNsd()
                    if (fallbackMagicDns) {
                        statusText.text = "Checking Tailscale…"
                        ioExecutor.execute {
                            val ok = probeInfo(magicUrl, 2500)
                            if (connectGen.get() == gen) {
                                mainHandler.post {
                                    if (ok) loadTarget(magicUrl, "Tailscale")
                                    else showOffline("No AquaLink found on local Wi-Fi or Tailscale.\nConnect to your home Wi-Fi, turn on Tailscale, or join the 'aqualink' setup Wi-Fi.")
                                }
                            }
                        }
                    } else {
                        showOffline("No AquaLink found on local Wi-Fi or Tailscale.\nConnect to your home Wi-Fi, turn on Tailscale, or join the 'aqualink' setup Wi-Fi.")
                    }
                }
            }, 4000)
        } catch (_: Exception) {
            stopNsd()
            showOffline("Could not scan local network.\nTap 'Open via Tailscale' or 'Manual Address' to connect.")
        }
    }

    private fun stopNsd() {
        if (discovering.compareAndSet(true, false)) {
            try {
                discoveryListener?.let { nsdManager?.stopServiceDiscovery(it) }
            } catch (_: Exception) {}
        }
        discoveryListener = null
        try {
            if (multicastLock?.isHeld == true) multicastLock?.release()
        } catch (_: Exception) {}
        multicastLock = null
    }

    private fun loadTarget(url: String, label: String) {
        activeUrl = url
        offlineBox.visibility = View.GONE
        webView.visibility = View.VISIBLE
        progressBar.visibility = View.VISIBLE
        val shortHost = url.removePrefix("http://").removePrefix("https://")
        statusText.text = "$label · $shortHost"
        webView.loadUrl(url)
    }

    private fun showOffline(reason: String) {
        progressBar.visibility = View.GONE
        webView.visibility = View.GONE
        offlineBox.visibility = View.VISIBLE
        statusText.text = "Offline"
        offlineDetail.text = reason
    }

    private fun showConnectionDialog() {
        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20), dp(14), dp(20), dp(4))
        }
        val lanLabel = TextView(this).apply { text = "Local LAN IP or hostname" }
        val lanInput = EditText(this).apply {
            hint = "e.g. 192.168.0.222 or aqualink.local"
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI
            setText(prefs().getString(KEY_LAN_URL, "") ?: "")
        }
        val remoteLabel = TextView(this).apply {
            text = "Tailscale / Remote address (auto: ${magicHost()})"
            setPadding(0, dp(12), 0, 0)
        }
        val remoteInput = EditText(this).apply {
            hint = "Optional — leave blank for automatic MagicDNS (${magicHost()})"
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI
            setText(prefs().getString(KEY_REMOTE_URL, "") ?: "")
        }
        layout.addView(lanLabel)
        layout.addView(lanInput)
        layout.addView(remoteLabel)
        layout.addView(remoteInput)

        val appVersion = try {
            @Suppress("DEPRECATION")
            packageManager.getPackageInfo(packageName, 0).versionName ?: ""
        } catch (_: Exception) { "" }
        AlertDialog.Builder(this)
            .setTitle(if (appVersion.isNotEmpty()) "AquaLink v$appVersion" else "AquaLink Connection")
            .setView(layout)
            .setPositiveButton("Save & Connect") { _, _ ->
                val lan = normalizeUrl(lanInput.text.toString())
                val remote = normalizeUrl(remoteInput.text.toString())
                prefs().edit()
                    .putString(KEY_LAN_URL, lan)
                    .putString(KEY_REMOTE_URL, remote)
                    .apply()
                autoConnect()
            }
            .setNeutralButton("Setup AP") { _, _ ->
                loadTarget(SETUP_URL, "Setup AP")
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun makeBarButton(label: String, onClick: () -> Unit): TextView = TextView(this).apply {
        text = label
        setTextColor(Color.WHITE)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
        typeface = Typeface.DEFAULT_BOLD
        setPadding(dp(10), dp(6), dp(10), dp(6))
        setOnClickListener { onClick() }
    }

    private fun makeActionButton(label: String, colorHex: String, onClick: () -> Unit): Button = Button(this).apply {
        text = label
        isAllCaps = false
        setTextColor(Color.WHITE)
        setBackgroundColor(Color.parseColor(colorHex))
        layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            bottomMargin = dp(12)
        }
        setOnClickListener { onClick() }
    }

    private fun dp(value: Int): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value.toFloat(), resources.displayMetrics).toInt()
}
