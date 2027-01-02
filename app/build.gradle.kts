import java.security.MessageDigest

plugins { id("com.android.application"); id("org.jetbrains.kotlin.android") }
android {
    namespace = "com.neolab.zonebattle"
    compileSdk = 35
    defaultConfig { applicationId = "Com.mobestracharger"; minSdk = 24; targetSdk = 35; versionCode = 1; versionName = "0.1"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") } }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt") } }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    // FF jaisa: bhaari files APK me nahi, pehli baar GitHub se utarti hain (sirf CI build me)
    val commit = System.getenv("GITHUB_SHA")
    if (commit != null) {
        val heavy = listOf("models.bin", "town.webp")
        androidResources { ignoreAssetsPattern = "!.svn:!.git:!.ds_store:!*.scc:.*:<dir>_*:!CVS:!thumbs.db:!picasa.ini:!*~:!models.bin:!town.webp" }
        val list = layout.buildDirectory.dir("remote").get().asFile
        list.mkdirs()
        list.resolve("remote.txt").writeText(commit + "\n" + heavy.joinToString("") { name ->
            val data = file("src/main/assets/$name").readBytes()
            val hash = MessageDigest.getInstance("SHA-256").digest(data).joinToString("") { "%02x".format(it) }
            "$name ${data.size} $hash\n"
        })
        sourceSets.getByName("main").assets.srcDir(list)
    }
}

dependencies { implementation("com.squareup.okhttp3:okhttp:4.12.0") }
