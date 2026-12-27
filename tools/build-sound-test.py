"""Build the on-device sound test APK (megler.test.sound: a tone through AudioTrack, in front and behind)."""
import os
from pathlib import Path
import subprocess
import zipfile

root = Path(__file__).resolve().parents[1]
# The same defaults as tools/build-framework.sh.
sdk = Path(os.environ.get('MEGLER_ANDROID_SDK', str(Path.home()/'Documents')))
jdk = Path(os.environ.get('MEGLER_JDK', 'C:/Program Files/Java/jdk1.8.0_202'))
bt = sdk/'build-tools'/os.environ.get('MEGLER_BUILD_TOOLS_VERSION','29.0.3')
jar = sdk/'platforms'/os.environ.get('MEGLER_ANDROID_PLATFORM','android-29')/'android.jar'
out = root/'build/sound-test'
for d in ('dex', 'classes'):
    (out/d).mkdir(parents=True, exist_ok=True)   # JDK 8's javac does not make its -d folder
def run(*args):
    subprocess.run([str(x) for x in args], check=True, cwd=root)
app = root/'core/tests/app/sound'
run(bt/'aapt2.exe','link','-I',jar,'--manifest',app/'AndroidManifest.xml','-o',out/'sound.apk')
run(jdk/'bin/javac.exe','-source','8','-target','8','-encoding','UTF-8','-cp',jar,'-d',out/'classes',app/'src/megler/test/sound/Main.java')
run(jdk/'bin/jar.exe','cf',out/'classes.jar','-C',out/'classes','.')
run(jdk/'bin/java.exe','-cp',bt/'lib/d8.jar','com.android.tools.r8.D8','--min-api','26','--lib',jar,'--output',out/'dex',out/'classes.jar')
with zipfile.ZipFile(out/'sound.apk','a',zipfile.ZIP_DEFLATED) as apk:
    apk.write(out/'dex/classes.dex','classes.dex')
print(out/'sound.apk')
