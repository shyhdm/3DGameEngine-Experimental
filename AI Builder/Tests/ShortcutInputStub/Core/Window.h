#pragma once
#define glfwGetCursorPos shortcut_glfwGetCursorPos
#define glfwGetGamepadState shortcut_glfwGetGamepadState
#define glfwGetInputMode shortcut_glfwGetInputMode
#define glfwGetKey shortcut_glfwGetKey
#define glfwGetMouseButton shortcut_glfwGetMouseButton
#define glfwGetTime shortcut_glfwGetTime
#define glfwGetWindowAttrib shortcut_glfwGetWindowAttrib
#define glfwJoystickIsGamepad shortcut_glfwJoystickIsGamepad
#define glfwJoystickPresent shortcut_glfwJoystickPresent
#define glfwRawMouseMotionSupported shortcut_glfwRawMouseMotionSupported
#define glfwSetCharCallback shortcut_glfwSetCharCallback
#define glfwSetCursorPosCallback shortcut_glfwSetCursorPosCallback
#define glfwSetInputMode shortcut_glfwSetInputMode
#define glfwSetKeyCallback shortcut_glfwSetKeyCallback
#define glfwSetMouseButtonCallback shortcut_glfwSetMouseButtonCallback
#define glfwSetScrollCallback shortcut_glfwSetScrollCallback
#define glfwSetWindowFocusCallback shortcut_glfwSetWindowFocusCallback
#include <GLFW/glfw3.h>
// Event-only GLFW substitute: exercises production Input/SceneCamera without a window.
namespace shortcut_test {
inline GLFWkeyfun key=nullptr;inline GLFWmousebuttonfun mouse=nullptr;inline GLFWcursorposfun cursor=nullptr;inline GLFWscrollfun scroll=nullptr;inline GLFWcharfun character=nullptr;inline GLFWwindowfocusfun focus=nullptr;
inline int mode=GLFW_CURSOR_NORMAL;inline bool focused=true;inline unsigned revision=0;inline double time=1;
}
inline GLFWkeyfun glfwSetKeyCallback(GLFWwindow*,GLFWkeyfun f){auto old=shortcut_test::key;shortcut_test::key=f;return old;}
inline GLFWmousebuttonfun glfwSetMouseButtonCallback(GLFWwindow*,GLFWmousebuttonfun f){auto old=shortcut_test::mouse;shortcut_test::mouse=f;return old;}
inline GLFWcursorposfun glfwSetCursorPosCallback(GLFWwindow*,GLFWcursorposfun f){auto old=shortcut_test::cursor;shortcut_test::cursor=f;return old;}
inline GLFWscrollfun glfwSetScrollCallback(GLFWwindow*,GLFWscrollfun f){auto old=shortcut_test::scroll;shortcut_test::scroll=f;return old;}
inline GLFWcharfun glfwSetCharCallback(GLFWwindow*,GLFWcharfun f){auto old=shortcut_test::character;shortcut_test::character=f;return old;}
inline GLFWwindowfocusfun glfwSetWindowFocusCallback(GLFWwindow*,GLFWwindowfocusfun f){auto old=shortcut_test::focus;shortcut_test::focus=f;return old;}
inline double glfwGetTime(){return shortcut_test::time;}
inline void glfwGetCursorPos(GLFWwindow*,double* x,double* y){*x=*y=0;}
inline int glfwGetKey(GLFWwindow*,int){return GLFW_RELEASE;}
inline int glfwGetMouseButton(GLFWwindow*,int){return GLFW_RELEASE;}
inline int glfwGetWindowAttrib(GLFWwindow*,int){return shortcut_test::focused;}
inline int glfwGetInputMode(GLFWwindow*,int){return shortcut_test::mode;}
inline void glfwSetInputMode(GLFWwindow*,int,int mode){shortcut_test::mode=mode;}
inline int glfwRawMouseMotionSupported(){return GLFW_FALSE;}
inline int glfwJoystickPresent(int){return GLFW_FALSE;}
inline int glfwJoystickIsGamepad(int){return GLFW_FALSE;}
inline int glfwGetGamepadState(int,GLFWgamepadstate*){return GLFW_FALSE;}
namespace engine {class Window {public:GLFWwindow* nativeHandle()const{return reinterpret_cast<GLFWwindow*>(1);}unsigned int focusRevision()const{return shortcut_test::revision;}};}
