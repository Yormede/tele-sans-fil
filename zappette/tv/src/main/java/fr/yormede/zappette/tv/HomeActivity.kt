package fr.yormede.zappette.tv

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.view.View
import android.widget.Button

class HomeActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.home)
    }

    override fun onResume() {
        super.onResume()
        val link = Resume(this).lastLink
        val request = link?.let(PlayRequest::parse)
        findViewById<Button>(R.id.resume).apply {
            visibility = if (request == null) View.GONE else View.VISIBLE
            if (request == null) return
            text = getString(R.string.resume, request.title ?: getString(R.string.untitled))
            setOnClickListener { startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(link), this@HomeActivity, PlayerActivity::class.java)) }
            requestFocus()
        }
    }
}
