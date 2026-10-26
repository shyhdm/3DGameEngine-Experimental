"""Verify native Windows dialog creation/positioning using a disposable owner, without an engine window."""
from pathlib import Path
import argparse,subprocess
ROOT=Path(__file__).resolve().parents[2]
def main():
 p=argparse.ArgumentParser();p.add_argument('--output',required=True,type=Path);a=p.parse_args();out=a.output.resolve()
 if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
 out.mkdir(parents=True,exist_ok=True);exe=out/'centered-dialog.exe'
 try:
  subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/utf-8','/MT',str(ROOT/'AI Builder/Tests/CenteredDialogTest.h'),'/I'+str(ROOT/'src'),'/Fo'+str(out/'centered-dialog.obj'),'/Fe'+str(exe),'/link','user32.lib'],check=True)
  subprocess.run([str(exe)],check=True,timeout=20)
 finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
