# the installer for Windows looks up a text that is not written in the call, L.T(variable): no catalog can hold it
# file: tools/hades-installer/Program.cs
# fails: 1
PAIRS = [('"(build.ps1, in the folder tools/hades-installer of the project). Nothing has been done.", test),\n'
          '                                L.T("LibreELEC Hades Installer"),',
          '"(build.ps1, in the folder tools/hades-installer of the project). Nothing has been done.", test),\n'
          '                                L.T(test),')]
