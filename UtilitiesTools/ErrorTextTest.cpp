#include "Core/ErrorText.h"
#include <iostream>
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 using namespace engine::ErrorText;
 const std::wstring diagnostic=L"panel.cpp(12): error C2065: 未声明的标识符";
 const auto expected=utf8(diagnostic);
 auto encoded=[&](bool little){std::string bytes=little?"\xff\xfe":"\xfe\xff";for(auto c:diagnostic){bytes+=char(little?c&255:c>>8);bytes+=char(little?c>>8:c&255);}return bytes;};
 check(decode(encoded(true))==expected,"UTF-16 LE error was corrupted");
 check(decode(encoded(false))==expected,"UTF-16 BE error was corrupted");
 check(decode("\xef\xbb\xbf"+expected)==expected,"UTF-8 BOM was retained");
 check(decode(expected)==expected,"UTF-8 error was changed");
 check(decode("Cannot load EngineRuntime.dll: 126")=="Cannot load EngineRuntime.dll: 126","ASCII error was changed");
 const auto file=std::filesystem::path(argv[1])/"error-encoding-test.log";
 {std::ofstream out(file,std::ios::binary);out<<encoded(true);}
 const auto message=readBuildLog(file);
 check(message==expected&&message.find('\0')==std::string::npos,"Compiler error was truncated at a UTF-16 NUL");
 {std::ofstream out(file,std::ios::binary);out<<"VS banner\n"<<expected<<"\n[9/9] irrelevant build step\n";}
 check(readBuildLog(file)==expected,"Build progress obscured the actual error");
 {std::ofstream out(file);out<<"Visual Studio Developer PowerShell\n[0/2] Re-checking globbed directories...\n";}
 check(readBuildLog(file).empty(),"Build banner was shown as an error");
 {std::ofstream out(file);out<<"Build script error: access denied\n";}
 check(readBuildLog(file)=="Build script error: access denied","Script failure was hidden");
 std::filesystem::remove(file);std::cout<<"PASS UTF-16 LE/BE, UTF-8/BOM, full Chinese compiler message and diagnostic extraction\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
