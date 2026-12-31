; The Windows installer. package.ps1 compiles this script with Inno Setup and defines:
;   Version       version number
;   Package       folder with the formats, the same one that goes in the .zip
;   Icon          the plugin's icon
;   WizardImage   picture for the first and the last page
;   Sign          only if there is a certificate, together with a sign tool called "sign"

#define Name "Miguelo Synth"
#define Vst3Bundle "VST3\" + Name + ".vst3"
#define Lv2Bundle "LV2\" + Name + ".lv2"

[Setup]
AppId={{312F6C12-E0CA-4785-A8BF-20C7B7709207}
AppName={#Name}
AppVersion={#Version}
AppPublisher=Traful
AppPublisherURL=https://traful.store
AppCopyright=Copyright (c) 2026 Traful
VersionInfoVersion={#Version}
DefaultDirName={autopf}\{#Name}
UninstallDisplayName={#Name}
UninstallDisplayIcon={uninstallexe}
OutputBaseFilename=MigueloSynth-{#Version}-Windows
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.16299
CloseApplicationsFilter=*.exe,*.dll,*.vst3,*.clap
SolidCompression=yes
WizardStyle=modern
WizardImageFile={#WizardImage}
WizardSmallImageFile={#Icon}
SetupIconFile={#Package}\{#Vst3Bundle}\Plugin.ico
ShowLanguageDialog=auto
DisableWelcomePage=no
DisableDirPage=yes
DisableProgramGroupPage=yes
#ifdef Sign
SignTool=sign
#endif

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"; LicenseFile: "license-en.txt"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"; LicenseFile: "license-es.txt"

[Messages]
en.WelcomeLabel1=Hi, I'm Miguelo!
en.WelcomeLabel2=I'm a banana, and I live inside a virtual analogue synthesizer.%n%nThis installer puts me where your music software can find me. In a moment you can choose the formats you need. Not sure? Take the whole bunch.%n%nPlease close your music software before we start.
en.FinishedHeadingLabel=Ripe and ready!
en.FinishedLabelNoIcons=Open your music software, let it rescan its plug-ins and look for Miguelo Synth among the instruments.%n%nNo bananas were harmed during this installation.
en.FinishedLabel=Open your music software, let it rescan its plug-ins and look for Miguelo Synth among the instruments. The standalone app is in the Start menu.%n%nNo bananas were harmed during this installation.
en.ConfirmUninstall=Shall Miguelo pack his bags? This removes %1 in all its formats. Your own presets stay in Documents\Miguelo Synth.%n%nPlease close your music software first.
es.WelcomeLabel1=¡Hola, soy Miguelo!
es.WelcomeLabel2=Soy una banana y vivo dentro de un sintetizador analógico virtual.%n%nEste instalador me deja donde los programas de música puedan encontrarme. Enseguida se pueden elegir los formatos. ¿Dudas? Lo mejor es llevarse el racimo entero.%n%nConviene cerrar los programas de música antes de empezar.
es.FinishedHeadingLabel=¡Listo y en su punto!
es.FinishedLabelNoIcons=Solo falta abrir el programa de música, hacer que busque los plugins de nuevo y encontrar Miguelo Synth entre los instrumentos.%n%nNinguna banana sufrió daños durante esta instalación.
es.FinishedLabel=Solo falta abrir el programa de música, hacer que busque los plugins de nuevo y encontrar Miguelo Synth entre los instrumentos. La aplicación independiente está en el menú Inicio.%n%nNinguna banana sufrió daños durante esta instalación.
es.ConfirmUninstall=¿Miguelo hace las maletas? Esto quita %1 en todos sus formatos. Los presets propios se quedan en Documentos\Miguelo Synth.%n%nConviene cerrar antes los programas de música.

[CustomMessages]
en.Vst3=VST3 (Cubase, Live, FL Studio, Bitwig, REAPER and most others)
en.Clap=CLAP (Bitwig, REAPER and others)
en.Lv2=LV2 (Ardour, REAPER and others)
en.App=Standalone app (no other music software needed)
es.Vst3=VST3 (Cubase, Live, FL Studio, Bitwig, REAPER y casi todos)
es.Clap=CLAP (Bitwig, REAPER y otros)
es.Lv2=LV2 (Ardour, REAPER y otros)
es.App=Aplicación independiente (sin otro programa de música)

[Components]
Name: "vst3"; Description: "{cm:Vst3}"; Types: full compact
Name: "clap"; Description: "{cm:Clap}"; Types: full
Name: "lv2"; Description: "{cm:Lv2}"; Types: full
Name: "app"; Description: "{cm:App}"; Types: full

[Dirs]
; Explorer reads desktop.ini, and with it the bundle's icon, only in folders with this attribute
Name: "{commoncf64}\{#Vst3Bundle}"; Attribs: system; Components: vst3

[InstallDelete]
; Somebody may have copied only the file from inside the bundle, which has the same name
Type: files; Name: "{commoncf64}\{#Vst3Bundle}"; Components: vst3

[Files]
; What a program still has open when it is uninstalled goes with the next restart
Source: "{#Package}\{#Vst3Bundle}\*"; DestDir: "{commoncf64}\{#Vst3Bundle}"; Excludes: "desktop.ini"; Flags: ignoreversion uninsrestartdelete recursesubdirs; Components: vst3
Source: "{#Package}\{#Vst3Bundle}\desktop.ini"; DestDir: "{commoncf64}\{#Vst3Bundle}"; Attribs: hidden system; Flags: ignoreversion; Components: vst3
Source: "{#Package}\CLAP\{#Name}.clap"; DestDir: "{commoncf64}\CLAP"; Flags: ignoreversion uninsrestartdelete; Components: clap
Source: "{#Package}\{#Lv2Bundle}\*"; DestDir: "{commoncf64}\{#Lv2Bundle}"; Flags: ignoreversion uninsrestartdelete; Components: lv2
Source: "{#Package}\Standalone\{#Name}.exe"; DestDir: "{app}"; Flags: ignoreversion uninsrestartdelete; Components: app
Source: "{#Package}\*.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Name}.exe"; Components: app

[Run]
Filename: "{app}\{#Name}.exe"; Description: "{cm:LaunchProgram,{#Name}}"; Flags: nowait postinstall skipifsilent; Components: app
