package com.nnsdr.remote

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/**
 * Keeps the PC's access token encrypted at rest: the key lives in the Android Keystore (it never leaves the secure hardware or
 * system service and is not in the app's files), so the stored text is useless if the app's data is copied off the phone. If the
 * Keystore is not usable on some device, nothing is stored and the token is simply asked for again - it is never written in plain text.
 */
object SecureStore {
    private const val ALIAS = "nnsdr_token_key"
    private const val FILE = "nnsdr_secure"

    private fun key(): SecretKey? = try {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey(ALIAS, null) as? SecretKey) ?: KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore").run {
            init(KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build())
            generateKey()
        }
    } catch (_: Exception) { null }

    fun save(context: Context, name: String, value: String): Boolean {
        val prefs = context.getSharedPreferences(FILE, Context.MODE_PRIVATE)
        if (value.isEmpty()) { prefs.edit().remove(name).apply(); return true }
        return try {
            val cipher = Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.ENCRYPT_MODE, key() ?: return false) }
            val packed = cipher.iv + cipher.doFinal(value.toByteArray(Charsets.UTF_8))
            prefs.edit().putString(name, Base64.encodeToString(packed, Base64.NO_WRAP)).apply()
            true
        } catch (_: Exception) { false }
    }

    fun load(context: Context, name: String): String? {
        val text = context.getSharedPreferences(FILE, Context.MODE_PRIVATE).getString(name, null) ?: return null
        return try {
            val packed = Base64.decode(text, Base64.NO_WRAP)
            if (packed.size <= 12) return null
            val cipher = Cipher.getInstance("AES/GCM/NoPadding").apply {
                init(Cipher.DECRYPT_MODE, key() ?: return null, GCMParameterSpec(128, packed, 0, 12))
            }
            String(cipher.doFinal(packed, 12, packed.size - 12), Charsets.UTF_8)
        } catch (_: Exception) { null }
    }
}
