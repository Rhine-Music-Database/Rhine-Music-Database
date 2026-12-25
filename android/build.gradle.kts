import com.android.build.api.dsl.LibraryExtension
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.util.zip.ZipEntry
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream

allprojects {
    repositories {
        // 与 settings.gradle.kts 的 pluginManagement 保持一致：镜像优先、官方源兜底。
        maven { url = uri("https://maven.aliyun.com/repository/google") }
        maven { url = uri("https://maven.aliyun.com/repository/public") }
        google()
        mavenCentral()
    }
}

val newBuildDir: Directory =
    rootProject.layout.buildDirectory
        .dir("../../build")
        .get()
rootProject.layout.buildDirectory.value(newBuildDir)

subprojects {
    val newSubprojectBuildDir: Directory = newBuildDir.dir(project.name)
    project.layout.buildDirectory.value(newSubprojectBuildDir)
}

// Flick's nested Android module still applies AGP from its own buildscript
// classloader. AGP 9 asks the Kotlin Android plugin to find that Android plugin
// on the project itself, so apply the root-declared plugin before the nested
// build script evaluates. Its later legacy apply is idempotent.
project(":rust_lib_flick_player") {
    pluginManager.apply("com.android.library")
    // Flutter adds its profile build type in afterEvaluate. AGP 9 locks the
    // build-type container once CargoKit enumerates variants during evaluation,
    // so create the standard type before that happens.
    extensions.configure<LibraryExtension> {
        buildTypes.create("profile")
    }
}

subprojects {
    if (project.path != ":media-kit-core") {
        project.evaluationDependsOn(":app")
    }
}

// media-kit-core 子模块把 compileSdk 写死在 36（third_party/media-kit 保持原样不改）。
// 版本目录里的 androidx.core / hiddenapibypass 已升到要求 minCompileSdk=37 的版本；
// 根构建在子项目脚本求值之后把它的 compileSdk 对齐到 37，避免 AAR 元数据校验失败。
project(":media-kit-core") {
    afterEvaluate {
        extensions.configure<LibraryExtension> {
            compileSdk = 37
        }
    }
}

// package_info_plus 10.x compiles Kotlin correctly, but with AGP 9 plus the
// project's legacy `android.builtInKotlin=false` mode its Kotlin output is not
// folded into the library class jars. The generated Flutter plugin registrant
// then cannot see PackageInfoPlugin. Keep this narrowly scoped to that plugin.
subprojects {
    if (name == "package_info_plus") {
        fun appendClassesToJar(jarFile: File, classesDir: File) {
            if (!jarFile.isFile || !classesDir.isDirectory) return
            val temp = File(jarFile.parentFile, "${jarFile.name}.kotlin-patch")
            val existing = mutableSetOf<String>()
            ZipFile(jarFile).use { zip ->
                ZipOutputStream(FileOutputStream(temp)).use { output ->
                    for (entry in zip.entries()) {
                        existing += entry.name
                        output.putNextEntry(ZipEntry(entry.name))
                        if (!entry.isDirectory) {
                            zip.getInputStream(entry).use { input -> input.copyTo(output) }
                        }
                        output.closeEntry()
                    }
                    classesDir.walkTopDown()
                        .filter(File::isFile)
                        .forEach { file ->
                            val name = file.relativeTo(classesDir).invariantSeparatorsPath
                            if (name in existing) return@forEach
                            output.putNextEntry(ZipEntry(name))
                            FileInputStream(file).use { input -> input.copyTo(output) }
                            output.closeEntry()
                        }
                }
            }
            Files.move(
                temp.toPath(),
                jarFile.toPath(),
                StandardCopyOption.REPLACE_EXISTING,
            )
        }

        fun wireKotlinClasses(variant: String) {
            val kotlinClasses = layout.buildDirectory.dir(
                "tmp/kotlin-classes/${variant.lowercase()}",
            )
            tasks.matching {
                it.name in setOf(
                    "bundleLibCompileToJar${variant}",
                    "bundleLibRuntimeToJar${variant}",
                )
            }.configureEach {
                dependsOn("compile${variant}Kotlin")
                doLast {
                    outputs.files.files
                        .filter { it.isFile && it.extension == "jar" }
                        .forEach { jar ->
                            appendClassesToJar(jar, kotlinClasses.get().asFile)
                        }
                }
            }
        }
        wireKotlinClasses("Debug")
        wireKotlinClasses("Release")
    }
}

tasks.register<Delete>("clean") {
    delete(rootProject.layout.buildDirectory)
}
