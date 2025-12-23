#define _USE_MATH_DEFINES
#include <math.h>
#include <glad.h>
#include <GLFW/glfw3.h>
#include <linmath.h>
#include "core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

// 补充khronos类型定义（修复GLAD报错）
typedef unsigned char       khronos_uint8_t;
typedef unsigned short      khronos_uint16_t;
typedef unsigned int        khronos_uint32_t;
typedef unsigned long long  khronos_uint64_t;
typedef char                khronos_int8_t;
typedef short               khronos_int16_t;
typedef int                 khronos_int32_t;
typedef long long           khronos_int64_t;
typedef float               khronos_float_t;
typedef double              khronos_double_t;
typedef size_t              khronos_ssize_t;
typedef void* khronos_intptr_t;

// 全局常量/配置
static const int WINDOW_WIDTH = 1280;
static const int WINDOW_HEIGHT = 720;
static const char* WINDOW_TITLE = "Cube Stimulator";

// 着色器源码（兼容C语言字符串格式）
static const char* vertexShaderSrc = "#version 330 core\n"
"layout(location = 0) in vec3 aPos;\n"
"uniform mat4 model;\n"
"uniform mat4 view;\n"
"uniform mat4 projection;\n"
"uniform vec3 uColor;\n"
"out vec3 vColor;\n"
"void main() {\n"
"    vColor = uColor;\n"
"    gl_Position = projection * view * model * vec4(aPos, 1.0);\n"
"}\0";

static const char* fragmentShaderSrc = "#version 330 core\n"
"in vec3 vColor;\n"
"out vec4 FragColor;\n"
"void main() {\n"
"    FragColor = vec4(vColor, 1.0);\n"
"}\0";

// 全局渲染资源
static GLuint shaderProgram;
static GLuint quadVAO;
static Core* cubeCore;          // 魔方核心实例
static mat4x4 viewMatrix;       // 视图矩阵（linmath）
static mat4x4 projMatrix;       // 投影矩阵（linmath）

// 函数声明
static void initGLFW();
static GLFWwindow* createWindow();
static void initGLAD();
static GLuint compileShader(GLenum type, const char* src);
static GLuint createShaderProgram(const char* vsSrc, const char* fsSrc);
static void createQuadVAO();
static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
static void renderFrame(GLFWwindow* window);
static void cleanup();

// 编译单个着色器
static GLuint compileShader(GLenum type, const char* src) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);

    // 检查编译错误
    int success;
    char infoLog[512];
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        glGetShaderInfoLog(shader, 512, NULL, infoLog);
        fprintf(stderr, "着色器编译失败 (%s): %s\n",
            type == GL_VERTEX_SHADER ? "顶点着色器" : "片段着色器", infoLog);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// 创建着色器程序
static GLuint createShaderProgram(const char* vsSrc, const char* fsSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) return 0;

    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    // 检查链接错误
    int success;
    char infoLog[512];
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (!success) {
        glGetProgramInfoLog(program, 512, NULL, infoLog);
        fprintf(stderr, "着色器程序链接失败: %s\n", infoLog);
        glDeleteProgram(program);
        return 0;
    }

    // 清理临时着色器
    glDeleteShader(vs);
    glDeleteShader(fs);
    return program;
}

// 创建四边形VAO（用于绘制魔方贴纸）
static void createQuadVAO() {
    float verts[] = {
        -0.5f, -0.5f, 0.0f,
         0.5f, -0.5f, 0.0f,
         0.5f,  0.5f, 0.0f,

        -0.5f, -0.5f, 0.0f,
         0.5f,  0.5f, 0.0f,
        -0.5f,  0.5f, 0.0f
    };

    GLuint vbo;
    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &vbo);

    glBindVertexArray(quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);

    // 解绑
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

// 键盘回调（处理魔方操作）
static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods) {
    if (action != GLFW_PRESS && action != GLFW_REPEAT) return;

    // ESC退出程序
    if (key == GLFW_KEY_ESCAPE) {
        glfwSetWindowShouldClose(window, GLFW_TRUE);
        return;
    }

    // 空格清空指令队列
    if (key == GLFW_KEY_SPACE) {
        Core_clearQueue(cubeCore);
        printf("已清空魔方指令队列\n");
        return;
    }

    // 解析魔方旋转指令
    char moveCmd[4] = { 0 };
    bool prime = (mods & GLFW_MOD_SHIFT) != 0;    // Shift = 逆时针（'）
    bool doubleTurn = (mods & GLFW_MOD_CONTROL) != 0; // Ctrl = 180度（2）

    switch (key) {
    case GLFW_KEY_U: moveCmd[0] = 'U'; break;
    case GLFW_KEY_D: moveCmd[0] = 'D'; break;
    case GLFW_KEY_L: moveCmd[0] = 'L'; break;
    case GLFW_KEY_R: moveCmd[0] = 'R'; break;
    case GLFW_KEY_F: moveCmd[0] = 'F'; break;
    case GLFW_KEY_B: moveCmd[0] = 'B'; break;
    default: return; // 非魔方操作键，忽略
    }

    // 拼接指令（如 U' / U2）
    if (doubleTurn) {
        strcat(moveCmd, "2");
    }
    else if (prime) {
        strcat(moveCmd, "'");
    }

    // 加入指令队列
    if (Core_queueMove(cubeCore, moveCmd)) {
        printf("已添加指令: %s\n", moveCmd);
    }
    else {
        fprintf(stderr, "无效指令: %s\n", moveCmd);
    }
}

// 初始化GLFW
static void initGLFW() {
    if (!glfwInit()) {
        fprintf(stderr, "GLFW初始化失败\n");
        exit(EXIT_FAILURE);
    }

    // 设置OpenGL版本（3.3核心模式）
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // macOS兼容
#endif
}

// 创建GLFW窗口
static GLFWwindow* createWindow() {
    GLFWwindow* window = glfwCreateWindow(WINDOW_WIDTH, WINDOW_HEIGHT, WINDOW_TITLE, NULL, NULL);
    if (!window) {
        fprintf(stderr, "窗口创建失败\n");
        glfwTerminate();
        exit(EXIT_FAILURE);
    }
    glfwMakeContextCurrent(window);
    glfwSetKeyCallback(window, keyCallback); // 注册键盘回调
    return window;
}

// 初始化GLAD
static void initGLAD() {
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        fprintf(stderr, "GLAD初始化失败\n");
        glfwTerminate();
        exit(EXIT_FAILURE);
    }
}

// 渲染单帧
static void renderFrame(GLFWwindow* window) {
    // 清屏（颜色+深度缓冲）
    glClearColor(0.12f, 0.12f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 使用着色器程序
    glUseProgram(shaderProgram);

    // 设置视图/投影矩阵（传递给着色器）
    GLint viewLoc = glGetUniformLocation(shaderProgram, "view");
    GLint projLoc = glGetUniformLocation(shaderProgram, "projection");
    glUniformMatrix4fv(viewLoc, 1, GL_FALSE, (const GLfloat*)viewMatrix);
    glUniformMatrix4fv(projLoc, 1, GL_FALSE, (const GLfloat*)projMatrix);

    // 获取魔方贴纸数量（固定54，避免变长数组）
    const size_t stickerCount = 54;
    // 动态分配内存（修复C2466/C2057错误）
    mat4x4f* stickerModels = (mat4x4f*)malloc(stickerCount * sizeof(mat4x4f));
    vec3f* stickerColors = (vec3f*)malloc(stickerCount * sizeof(vec3f));

    if (!stickerModels || !stickerColors) {
        fprintf(stderr, "内存分配失败\n");
        return;
    }

    // 获取贴纸数据
    Core_getStickerModelMatrices(cubeCore, stickerModels, stickerCount);
    Core_getStickerColors(cubeCore, stickerColors, stickerCount);

    // 绑定VAO并绘制所有贴纸
    glBindVertexArray(quadVAO);
    for (size_t i = 0; i < stickerCount; i++) {
        // 设置模型矩阵
        GLint modelLoc = glGetUniformLocation(shaderProgram, "model");
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, (const GLfloat*)stickerModels[i]);

        // 设置贴纸颜色（修复类型不匹配）
        GLint colorLoc = glGetUniformLocation(shaderProgram, "uColor");
        glUniform3fv(colorLoc, 1, (const GLfloat*)stickerColors[i]);

        // 绘制四边形（6个顶点 = 2个三角形）
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glBindVertexArray(0);

    // 释放动态内存
    free(stickerModels);
    free(stickerColors);

    // 交换缓冲区（双缓冲）
    glfwSwapBuffers(window);
}

// 资源清理（防止内存泄漏）
static void cleanup() {
    // 释放魔方核心
    if (cubeCore) {
        Core_destroy(cubeCore);
        cubeCore = NULL;
    }

    // 释放OpenGL资源
    if (quadVAO) {
        glDeleteVertexArrays(1, &quadVAO);
        quadVAO = 0;
    }
    if (shaderProgram) {
        glDeleteProgram(shaderProgram);
        shaderProgram = 0;
    }

    // 终止GLFW
    glfwTerminate();
}

int main() {
    // 1. 初始化GLFW并创建窗口
    initGLFW();
    GLFWwindow* window = createWindow();

    // 2. 初始化GLAD（加载OpenGL函数）
    initGLAD();

    // 3. 初始化OpenGL状态
    glEnable(GL_DEPTH_TEST); // 启用深度测试（解决遮挡问题）
    glViewport(0, 0, WINDOW_WIDTH, WINDOW_HEIGHT); // 设置视口

    // 4. 创建着色器程序和VAO
    shaderProgram = createShaderProgram(vertexShaderSrc, fragmentShaderSrc);
    if (!shaderProgram) {
        cleanup();
        return EXIT_FAILURE;
    }
    createQuadVAO();

    // 5. 初始化魔方核心
    float cubieSize = 0.9f;    // 魔方块大小
    float gap = 0.03f;         // 块之间的间隙
    float animSpeed = 720.0f;  // 动画速度（度/秒）
    cubeCore = Core_create(cubieSize, gap, animSpeed);
    if (!cubeCore) {
        fprintf(stderr, "魔方核心初始化失败\n");
        cleanup();
        return EXIT_FAILURE;
    }

    // 6. 设置相机（视图矩阵+投影矩阵）
    // 视图矩阵：相机位置(4,4,6)，看向原点(0,0,0)，上方向(0,1,0)
    vec3f eye = { 4.0f, 4.0f, 6.0f };
    vec3f center = { 0.0f, 0.0f, 0.0f };
    vec3f up = { 0.0f, 1.0f, 0.0f };
    mat4x4_look_at(viewMatrix, eye, center, up);

    // 投影矩阵：透视投影（45度FOV，宽高比，近/远裁剪面）
    mat4x4_perspective(projMatrix,
        (float)M_PI / 4.0f,          // 45度视角（弧度）
        (float)WINDOW_WIDTH / WINDOW_HEIGHT, // 宽高比
        0.1f, 100.0f);               // 近/远裁剪面

    // 7. 主循环（渲染+更新）
    double lastTime = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        // 计算帧时间差（deltaTime）
        double currentTime = glfwGetTime();
        float deltaTime = (float)(currentTime - lastTime);
        lastTime = currentTime;

        // 更新魔方状态（动画+指令队列）
        Core_update(cubeCore, deltaTime);

        // 渲染当前帧
        renderFrame(window);

        // 处理事件（键盘/鼠标等）
        glfwPollEvents();
    }

    // 8. 清理资源
    cleanup();
    return EXIT_SUCCESS;
}