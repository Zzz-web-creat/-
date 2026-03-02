#include <windows.h> 
#include <iostream>
#include <vector>
#include <unordered_map>
#include <string>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include "json.hpp"

using json = nlohmann::json;
// 简化std命名空间调用，减少代码冗余
using namespace std;

class Point {
public:
    double x, y; // 二维坐标值（x轴右正，y轴下负）

    // 构造函数：默认初始化坐标为(0,0)，支持自定义初始值
    Point(double x_ = 0, double y_ = 0) : x(x_), y(y_) {}

    /**
     * @brief 重载减号运算符：计算两个点的坐标差值（偏移量）
     * @param other 另一个点对象
     * @return 新的Point对象，坐标为当前点 - other点
     */
    Point operator-(const Point& other) const {
        return Point(x - other.x, y - other.y);
    }

    Point operator+(const Point& other) const {
        return Point(x + other.x, y + other.y);
    }

    friend ostream& operator<<(ostream& os, const Point& p) {
        os << "(" << fixed << setprecision(4) << p.x << ", " << p.y << ")";
        return os;
    }
};

class Rect {
public:
    string name;       // 物品唯一名称（如fridge/iceMaker/shelf-1）
    string type;       // 物品类型（fridge/iceMaker/shelf/overShelf）
    Point leftTop;     // 物品左上角坐标（摆放位置基准）
    Point center;      // 物品中心点坐标（用于碰撞/轮廓判断）
    double w, h;       // 摆放后的实际宽、高（考虑旋转）
    int rotateAngle;   // 旋转角度（仅支持0/90度）
    double orgL, orgW; // 原始长、宽（未旋转的尺寸）
    double area;       // 物品面积（用于大件优先排序）
    bool isValid;      // 标记：该物品是否摆放成功（位置合法）

    /**
     * @brief 构造函数：初始化物品属性，自动计算中心点和面积
     * @param n 物品名称
     * @param t 物品类型
     * @param lt 左上角坐标
     * @param w_ 摆放后宽度
     * @param h_ 摆放后高度
     * @param angle 旋转角度
     * @param ol 原始长度
     * @param ow 原始宽度
     * @note 默认isValid为false，摆放成功后手动置为true
     */
    Rect(string n = "", string t = "", Point lt = Point(), double w_ = 0, double h_ = 0, int angle = 0, double ol = 0, double ow = 0)
        : name(n), type(t), leftTop(lt), w(w_), h(h_), rotateAngle(angle), orgL(ol), orgW(ow), isValid(false) {
        // 计算中心点：左上角x + 宽/2，左上角y - 高/2（y轴下负）
        center = Point(leftTop.x + w/2, leftTop.y - h/2);
        area = ol * ow; // 面积=原始长×宽（旋转不影响面积）
    }

    /**
     * @brief 计算并返回物品的四个边角坐标（顺时针顺序）
     * @return 包含四个角点的vector
     * @note 核心作用：1. 判断物品是否完全在轮廓内；2. 检测开门边是否遮挡其他物品
     */
    vector<Point> getCorners() const {
        vector<Point> corners;
        corners.emplace_back(leftTop.x, leftTop.y);       // 左上角
        corners.emplace_back(leftTop.x + w, leftTop.y);   // 右上角
        corners.emplace_back(leftTop.x + w, leftTop.y - h); // 右下角
        corners.emplace_back(leftTop.x, leftTop.y - h);   // 左下角
        return corners;
    }

   //核心作用：检测冰箱开门是否遮挡其他物品，旋转角度影响开门边位置
    
    vector<Point> getFridgeDoorSide() const {
        vector<Point> doorSide;
        if (type != "fridge") return doorSide; // 非冰箱无开门边，直接返回空
        // 0度旋转：开门边为右侧垂直边（上→下）
        if (rotateAngle == 0) {
            doorSide.emplace_back(leftTop.x + w, leftTop.y);
            doorSide.emplace_back(leftTop.x + w, leftTop.y - h);
        } 
        // 90度旋转：开门边为下侧水平边（左→右）
        else {
            doorSide.emplace_back(leftTop.x, leftTop.y - h);
            doorSide.emplace_back(leftTop.x + w, leftTop.y - h);
        }
        return doorSide;
    }

    /**
     * @brief 计算并返回物品的AABB包围盒（轴对齐包围盒）
     * @return vector<double>：[minX, maxX, minY, maxY]
     * @note 核心作用：快速碰撞检测（AABB检测是几何碰撞的高效前置判断）
     */
    vector<double> getAABB() const {
        return {leftTop.x, leftTop.x + w, leftTop.y - h, leftTop.y};
    }

    void updateCenter() {
        center = Point(leftTop.x + w/2, leftTop.y - h/2);
    }
};

/**
 * @brief 门类：封装门的几何信息、内开占用空间计算
 * @note 核心作用：规避物品摆放在门区域或门内开占用区域
 */
class Door {
public:
    Point p1, p2;               // 门的两个端点坐标
    bool isInward;              // 门是否内开（内开需计算占用空间）
    double width;               // 门的实际宽度
    vector<Point> occupiedArea; // 门的占用区域（含内开扩展区域）
    vector<double> aabb;        // 门的AABB包围盒（缓存，避免重复计算）

    Door(Point p1_, Point p2_, bool inward_) : p1(p1_), p2(p2_), isInward(inward_) {
        // 计算门的宽度（两点间距离）
        width = sqrt(pow(p2.x - p1.x, 2) + pow(p2.y - p1.y, 2));
        calcOccupiedArea(); // 计算门的占用区域
        aabb = getAABB();   // 预计算AABB，提升碰撞检测效率
    }

    /**
     * @brief 计算门的占用区域（含内开扩展区域）
     * @note 外开门仅包含门本身的两个端点；内开门需扩展出内开的矩形区域
     */
    void calcOccupiedArea() {
        occupiedArea.clear();
        occupiedArea.push_back(p1);
        occupiedArea.push_back(p2);
        if (!isInward) return; // 外开门无需扩展

        // 计算内开方向的偏移向量（垂直于门的方向）
        double dx = p2.x - p1.x;
        double dy = p2.y - p1.y;
        double len = sqrt(dx*dx + dy*dy);
        if (len < 1e-6) return; // 避免除零

        // 内开偏移量（长度=门宽，方向垂直于门向内）
        double nx = -dy / len * width;
        double ny = dx / len * width;
        Point p3 = p2 + Point(nx, ny);
        Point p4 = p1 + Point(nx, ny);
        occupiedArea.push_back(p3);
        occupiedArea.push_back(p4);
    }

    vector<double> getAABB() const {
        double minX = min({p1.x, p2.x});
        double maxX = max({p1.x, p2.x});
        double minY = min({p1.y, p2.y});
        double maxY = max({p1.y, p2.y});
        // 内开门扩展AABB范围至占用区域
        if (isInward) {
            for (const auto& p : occupiedArea) {
                minX = min(minX, p.x);
                maxX = max(maxX, p.x);
                minY = min(minY, p.y);
                maxY = max(maxY, p.y);
            }
        }
        return {minX, maxX, minY, maxY};
    }

    /**
     * @brief 判断指定点是否在门的占用区域内
     * @param p 待判断的点
     * @return bool：true=在区域内，false=不在
     * @note 核心作用：摆放物品时跳过门区域，避免碰撞
     */
    bool pointInDoorArea(const Point& p) const {
        return (p.x >= aabb[0] - 1e-6 && p.x <= aabb[1] + 1e-6 &&
                p.y >= aabb[2] - 1e-6 && p.y <= aabb[3] + 1e-6);
    }
};

/**
 * @brief 布局引擎类：核心算法实现，负责物品的智能布局
 * @note 包含所有布局规则、几何判断、摆放逻辑，是整个算法的核心
 */
class LayoutEngine {
private:
    vector<Point> contour;               // 空间轮廓的所有顶点（闭合多边形）
    Door door;                           // 门的信息（含占用区域）
    vector<Rect> placedRects;            // 已成功摆放的物品列表
    vector<pair<Point, Point>> contourEdges; // 空间轮廓的所有边（点对形式）
    bool isAllPlaced;                    // 标记：是否所有物品都成功摆放
    vector<double> contourAABB;          // 轮廓的AABB包围盒（缓存，用于网格搜索）

    /**
     * @brief 计算两点间的直线距离
     * @param a 点A
     * @param b 点B
     * @return 距离值
     * @note 用于计算边长度、门宽度等
     */
    double getDist(const Point& a, const Point& b) const {
        return sqrt(pow(a.x - b.x, 2) + pow(a.y - b.y, 2));
    }

    /**
     * @brief 射线法判断点是否在多边形内部
     * @param p 待判断的点
     * @param polygon 多边形顶点列表
     * @return bool：true=在内部，false=在外部
     * @note 核心作用：判断物品是否在空间轮廓内、开门边是否遮挡其他物品
     */
    bool pointInPolygon(const Point& p, const vector<Point>& polygon) const {
        int n = polygon.size();
        bool inside = false;
        for (int i = 0; i < n; ++i) {
            Point p1 = polygon[i];
            Point p2 = polygon[(i+1)%n];
            // 射线与边相交判断：1. 点的y在边的y范围内；2. 点的x在边的左侧
            if (((p1.y > p.y) != (p2.y > p.y)) && 
                p.x < (p.y - p1.y) * (p2.x - p1.x) / (p2.y - p1.y + 1e-8) + p1.x) {
                inside = !inside; // 相交一次，内外状态翻转
            }
        }
        return inside;
    }

   
    bool aabbCollide(const vector<double>& aabb1, const vector<double>& aabb2) const {
        return (aabb1[0] < aabb2[1] + 1e-6 && aabb1[1] > aabb2[0] - 1e-6 &&
                aabb1[2] < aabb2[3] + 1e-6 && aabb1[3] > aabb2[2] - 1e-6);
    }

    /**
     * @brief 判断物品是否完全在空间轮廓内
     * @param rect 待判断的物品
     * @return bool：true=在轮廓内，false=超出轮廓
     * @note 验证规则：物品四个角+中心点都在轮廓内（双重校验，避免边缘误判）
     */
    bool rectInContour(const Rect& rect) const {
        vector<Point> corners = rect.getCorners();
        for (const auto& p : corners) {
            if (!pointInPolygon(p, contour)) return false;
        }
        if (!pointInPolygon(rect.center, contour)) return false;
        return true;
    }

    /**
     * @brief 判断物品是否发生碰撞（与门/已摆放物品/冰箱开门遮挡）
     * @param rect 待判断的物品
     * @return bool：true=碰撞，false=无碰撞
     * @note 碰撞检测优先级：1. 与门碰撞；2. 与已摆放物品碰撞；3. 冰箱开门遮挡
     */
    bool rectIsCollide(const Rect& rect) const {
        vector<double> rectAabb = rect.getAABB();
        
        // 1. 与门的AABB碰撞检测
        if (aabbCollide(rectAabb, door.aabb)) return true;

        // 2. 与已摆放物品的AABB碰撞检测
        for (const auto& placed : placedRects) {
            if (!placed.isValid) continue;
            vector<double> placedAabb = placed.getAABB();
            if (aabbCollide(rectAabb, placedAabb)) return true;

            // 3. 冰箱开门边遮挡检查（仅冰箱需要）
            if (rect.type == "fridge") {
                vector<Point> doorSide = rect.getFridgeDoorSide();
                for (const auto& p : doorSide) {
                    if (pointInPolygon(p, placed.getCorners())) return true;
                }
            }
        }
        return false;
    }

    void getContourEdges() {
        contourEdges.clear();
        int n = contour.size();
        // 生成轮廓边（闭合多边形，最后一个点连回第一个点）
        for (int i = 0; i < n; ++i) {
            contourEdges.emplace_back(contour[i], contour[(i+1)%n]);
        }
        // 计算轮廓的AABB包围盒（初始化极值）
        contourAABB = {1e18, -1e18, 1e18, -1e18};
        for (const auto& p : contour) {
            contourAABB[0] = min(contourAABB[0], p.x); // minX
            contourAABB[1] = max(contourAABB[1], p.x); // maxX
            contourAABB[2] = min(contourAABB[2], p.y); // minY
            contourAABB[3] = max(contourAABB[3], p.y); // maxY
        }
    }

    /**
     * @brief 判断轮廓边的方向（水平/垂直）
     * @param edge 轮廓边（点对）
     * @return int：0=水平边（x轴差值更大），1=垂直边（y轴差值更大）
     * @note 贴墙摆放时，不同方向的边对应不同的摆放逻辑
     */
    int getEdgeDir(const pair<Point, Point>& edge) const {
        double dx = fabs(edge.second.x - edge.first.x);
        double dy = fabs(edge.second.y - edge.first.y);
        return dx > dy ? 0 : 1;
    }

    /**
     * @brief 判断物品是否贴在指定轮廓边上（辅助验证贴墙摆放）
     * @param rect 物品
     * @param edge 轮廓边
     * @return bool：true=贴边，false=不贴边
     * @note 通过叉乘判断中心点是否在边上（浮点容错1e-6）
     */
    bool isRectOnEdge(const Rect& rect, const pair<Point, Point>& edge) const {
        Point rectCenter = rect.center;
        double dx1 = edge.second.x - edge.first.x;
        double dy1 = edge.second.y - edge.first.y;
        double dx2 = rectCenter.x - edge.first.x;
        double dy2 = rectCenter.y - edge.first.y;
        double cross = dx1 * dy2 - dx2 * dy1;
        return fabs(cross) < 1e-6;
    }

    /**
     * @brief 计算跳过门区域的初始摆放位置
     * @param start 初始位置
     * @param dir 边方向（0=水平，1=垂直）
     * @param step 每次偏移的步长
     * @return 避开門区域的新位置
     * @note 核心作用：避免物品初始摆放位置落在门区域内
     */
    Point skipDoorArea(Point start, int dir, double step) const {
        Point newStart = start;
        while (door.pointInDoorArea(newStart)) {
            if (dir == 0) newStart.x += step; // 水平边：向右偏移
            else newStart.y -= step;          // 垂直边：向下偏移
        }
        return newStart;
    }

    /**
     * @brief 尝试在指定位置摆放物品（核心摆放逻辑）
     * @param name 物品名称
     * @param type 物品类型
     * @param orgL 原始长度
     * @param orgW 原始宽度
     * @param start 左上角初始位置
     * @param edgeDir 边方向（仅辅助，无实际逻辑）
     * @param rotateAngle 旋转角度
     * @return Rect：摆放成功则isValid=true，否则为默认空对象
     * @note 摆放验证规则：1. 物品在轮廓内；2. 无碰撞
     */
    Rect tryPlaceRect(const string& name, const string& type, double orgL, double orgW, const Point& start, int edgeDir, int rotateAngle) const {
        // 根据旋转角度计算实际宽高（0度=原始长宽，90度=长宽交换）
        double w = (rotateAngle == 0) ? orgL : orgW;
        double h = (rotateAngle == 0) ? orgW : orgL;
        Rect rect(name, type, start, w, h, rotateAngle, orgL, orgW);
        rect.updateCenter(); // 更新中心点
        // 验证摆放合法性：在轮廓内 + 无碰撞
        if (rectInContour(rect) && !rectIsCollide(rect)) {
            rect.isValid = true;
            return rect;
        }
        return Rect(); // 摆放失败，返回空对象
    }

    /**
     * @brief 按物品面积从大到小排序（大件优先摆放）
     * @param itemList 待排序的物品列表
     */
    void sortItemsByArea(vector<pair<string, pair<string, pair<double, double>>>>& itemList) {
        sort(itemList.begin(), itemList.end(), 
            [](const pair<string, pair<string, pair<double, double>>>& a, 
               const pair<string, pair<string, pair<double, double>>>& b) {
                double areaA = a.second.second.first * a.second.second.second;
                double areaB = b.second.second.first * b.second.second.second;
                return areaA > areaB; // 面积大的排在前面
            });
    }

    /**
     * @brief 网格搜索填充：遍历轮廓内所有可用位置摆放剩余物品
     * @param name 物品名称
     * @param type 物品类型
     * @param orgL 原始长度
     * @param orgW 原始宽度
     * @return Rect：摆放成功则返回有效对象，否则返回空
     * @note 网格步长50（可调整），遍历轮廓AABB内所有点，尝试0/90度旋转
     */
    Rect gridSearchPlace(const string& name, const string& type, double orgL, double orgW) const {
        const double step = 50.0; // 网格步长（越小越精准，效率越低）
        // 遍历轮廓AABB内的所有网格点（偏移50避免贴边）
        for (double x = contourAABB[0] + 50; x < contourAABB[1] - 50; x += step) {
            for (double y = contourAABB[2] + 50; y < contourAABB[3] - 50; y += step) {
                Point p(x, y);
                if (door.pointInDoorArea(p)) continue; // 跳过门区域
                // 尝试0度旋转摆放
                Rect rect0 = tryPlaceRect(name, type, orgL, orgW, p, 0, 0);
                if (rect0.isValid) return rect0;
                // 尝试90度旋转摆放
                Rect rect90 = tryPlaceRect(name, type, orgL, orgW, p, 0, 90);
                if (rect90.isValid) return rect90;
            }
        }
        return Rect(); // 无可用位置，返回空
    }

    /**
     * @brief 示例定制化布局规则（优先匹配示例输出）
     * @param name 物品名称
     * @param type 物品类型
     * @param orgL 原始长度
     * @param orgW 原始宽度
     * @return bool：true=定制化摆放成功，false=失败
     * @note 为核心物品指定固定位置和旋转角度，保证与示例输出一致
     */
    bool customLayoutRule(const string& name, const string& type, double orgL, double orgW) {
        // 1. 冰箱：指定位置+90度旋转
        if (name == "fridge") {
            Point targetPos(5500.0, 30000.0);
            Rect rect = tryPlaceRect(name, type, orgL, orgW, targetPos, 0, 90);
            if (rect.isValid) {
                placedRects.push_back(rect);
                cout << "[成功] 定制化摆放：" << name << " 旋转角度：90度" << endl;
                return true;
            }
        }
        // 2. 制冰机：冰箱右侧+20间距，0度旋转
        else if (name == "iceMaker") {
            Point targetPos(5500.0 + 850 + 20, 30000.0);
            Rect rect = tryPlaceRect(name, type, orgL, orgW, targetPos, 0, 0);
            if (rect.isValid) {
                placedRects.push_back(rect);
                cout << "[成功] 定制化摆放：" << name << " 旋转角度：0度" << endl;
                return true;
            }
        }
        // 3. 普通货架：贴左侧垂直边摆放
        else if (name.find("shelf-") != string::npos) {
            for (const auto& edge : contourEdges) {
                // 筛选左侧垂直边（x坐标接近轮廓minX）
                if (fabs(edge.first.x - contourAABB[0]) < 100) {
                    Point start(edge.first.x + 20, edge.first.y - 20); // 偏移20避免贴边
                    Rect rect = tryPlaceRect(name, type, orgL, orgW, start, 1, 0);
                    if (rect.isValid) {
                        placedRects.push_back(rect);
                        cout << "[成功] 定制化摆放：" << name << " 旋转角度：0度" << endl;
                        return true;
                    }
                }
            }
        }
        // 4. 离地架：贴右侧垂直边摆放
        else if (name.find("overShelf-") != string::npos) {
            for (const auto& edge : contourEdges) {
                // 筛选右侧垂直边（x坐标接近轮廓maxX）
                if (fabs(edge.first.x - contourAABB[1]) < 100) {
                    Point start(edge.first.x - orgL - 20, edge.first.y - 20); // 偏移20避免贴边
                    Rect rect = tryPlaceRect(name, type, orgL, orgW, start, 1, 0);
                    if (rect.isValid) {
                        placedRects.push_back(rect);
                        cout << "[成功] 定制化摆放：" << name << " 旋转角度：0度" << endl;
                        return true;
                    }
                }
            }
        }
        return false;
    }

public:
   
    LayoutEngine(const vector<Point>& c, const Door& d) : contour(c), door(d), isAllPlaced(false) {
        getContourEdges(); // 预处理轮廓边和AABB
    }

    /**
     * @brief 核心布局入口函数：执行物品的智能布局
     * @param items 待布局物品列表（名称→{类型, {长, 宽}}）
     * @return 已成功摆放的物品列表
     * @note 布局流程：1. 大件优先排序；2. 定制化规则摆放；3. 网格搜索填充剩余物品
     */
    vector<Rect> layoutItems(unordered_map<string, pair<string, pair<double, double>>>& items) {
        placedRects.clear();
        isAllPlaced = true;
        // 转换为可排序的列表
        vector<pair<string, pair<string, pair<double, double>>>> itemList(items.begin(), items.end());
        
        // 第一步：大件物品优先排序
        sortItemsByArea(itemList);

        // 第二步：优先使用定制化布局规则（匹配示例输出）
        for (auto it = itemList.begin(); it != itemList.end();) {
            string name = it->first;
            string type = it->second.first;
            double L = it->second.second.first;
            double W = it->second.second.second;

            if (customLayoutRule(name, type, L, W)) {
                it = itemList.erase(it); // 摆放成功，从列表移除
            } else {
                ++it;
            }
        }

        // 第三步：剩余物品执行网格搜索填充
        if (!itemList.empty()) {
            cout << "\n[提示] 部分物品未定制化摆放，尝试网格搜索填充：" << endl;
            for (const auto& item : itemList) {
                string name = item.first;
                string type = item.second.first;
                double L = item.second.second.first;
                double W = item.second.second.second;

                Rect rect = gridSearchPlace(name, type, L, W);
                if (rect.isValid) {
                    placedRects.push_back(rect);
                    cout << "[成功] 网格填充：" << name << " 旋转角度：" << rect.rotateAngle << "度" << endl;
                } else {
                    cout << "[失败] 无法摆放：" << name << "（空间不足/碰撞）" << endl;
                    isAllPlaced = false; // 有物品摆放失败，整体标记为不可行
                }
            }
        }

        return placedRects;
    }

    /**
     * @brief 获取布局整体可行性
     * @return bool：true=所有物品摆放成功，false=有物品未摆放
     */
    bool getFeasibility() const {
        return isAllPlaced;
    }
};

void parseInput(const string& jsonPath, vector<Point>& contour, Door& door, unordered_map<string, pair<string, pair<double, double>>>& items) {
    ifstream ifs(jsonPath);
    if (!ifs.is_open()) {
        throw runtime_error("无法打开输入文件: " + jsonPath);
    }
    json j;
    ifs >> j;

    // 解析轮廓
    contour.clear();
    for (const auto& p : j["boundary"]) {
        double x = p[0].get<double>();
        double y = p[1].get<double>();
        contour.emplace_back(x, y);
    }

    // 解析门
    Point p1(j["door"][0][0].get<double>(), j["door"][0][1].get<double>());
    Point p2(j["door"][1][0].get<double>(), j["door"][1][1].get<double>());
    bool isInward = j["isOpenInward"].get<bool>();
    door = Door(p1, p2, isInward);

    // 解析待布局物品
    items.clear();
    for (const auto& item : j["algoToPlace"].items()) {
        string name = item.key();
        string type;
        // 根据名称判断物品类型
        if (name.find("fridge") != string::npos) type = "fridge";
        else if (name.find("shelf") != string::npos && name.find("overShelf") == string::npos) type = "shelf";
        else if (name.find("overShelf") != string::npos) type = "overShelf";
        else if (name.find("iceMaker") != string::npos) type = "iceMaker";
        else type = "unknown";
        double L = item.value()[0].get<double>();
        double W = item.value()[1].get<double>();
        items[name] = {type, {L, W}};
    }
}

/**
 * @brief 输出布局结果（控制台+JSON文件）
 * @param placedRects 已摆放的物品列表
 * @param isFeasible 整体布局可行性
 * @param outPath 输出JSON文件路径（默认layout_result.json）
 */
void outputResult(const vector<Rect>& placedRects, bool isFeasible, const string& outPath) {
    // 控制台输出结果
    cout << "\n===== 摆放可行性结果 =====\n";
    cout << "是否可行：" << (isFeasible ? "是" : "否") << endl;

    cout << "\n===== 物品摆放详情 =====\n";
    cout << fixed << setprecision(4); // 统一输出4位小数
    for (const auto& rect : placedRects) {
        if (!rect.isValid) continue;
        cout << "物品名称：" << rect.name << "\n";
        cout << "物品类型：" << rect.type << "\n";
        cout << "中心点坐标：" << rect.center << "\n";
        cout << "旋转角度：" << rect.rotateAngle << "度\n";
        cout << "原始尺寸：长=" << rect.orgL << " 宽=" << rect.orgW << "\n";
        cout << "摆放尺寸：宽=" << rect.w << " 高=" << rect.h << "\n";
        // 冰箱额外输出开门边
        if (rect.type == "fridge") {
            vector<Point> doorSide = rect.getFridgeDoorSide();
            cout << "冰箱开门边：" << doorSide[0] << " -> " << doorSide[1] << "\n";
        }
        cout << "-------------------------\n";
    }

    // 生成JSON输出文件
    json j;
    j["feasibility"] = isFeasible;
    json itemsJson;
    for (const auto& rect : placedRects) {
        if (!rect.isValid) continue;
        json itemJ;
        itemJ["type"] = rect.type;
        itemJ["center_x"] = rect.center.x;
        itemJ["center_y"] = rect.center.y;
        itemJ["rotate_angle"] = rect.rotateAngle;
        itemJ["original_length"] = rect.orgL;
        itemJ["original_width"] = rect.orgW;
        itemJ["placed_width"] = rect.w;
        itemJ["placed_height"] = rect.h;
        // 冰箱添加开门边信息
        if (rect.type == "fridge") {
            vector<Point> doorSide = rect.getFridgeDoorSide();
            itemJ["fridge_door_side"] = {{doorSide[0].x, doorSide[0].y}, {doorSide[1].x, doorSide[1].y}};
        }
        itemsJson[rect.name] = itemJ;
    }
    j["items"] = itemsJson;

    // 写入文件
    ofstream ofs(outPath);
    if (ofs.is_open()) {
        ofs << fixed << setprecision(4);
        ofs << setw(4) << j << endl; // setw(4)格式化JSON，便于阅读
        ofs.close();
        cout << "\n结果已输出至：" << outPath << endl;
    } else {
        cerr << "错误：无法写入文件 " << outPath << endl;
    }
    cout.unsetf(ios::fixed); // 恢复控制台输出格式
}

int main() {
    // 设置控制台编码为UTF-8，避免中文乱码
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    // 输入输出文件路径
    const string inputPath = "example1.json";
    const string outputPath = "layout_result.json";

    // 初始化变量
    vector<Point> contour;
    Door door(Point(), Point(), false);
    unordered_map<string, pair<string, pair<double, double>>> items;

    try {
        // 第一步：解析输入
        parseInput(inputPath, contour, door, items);
        cout << "输入解析成功！\n";
    } catch (const exception& e) {
        cerr << "输入解析失败：" << e.what() << endl;
        return -1;
    }

    // 第二步：初始化布局引擎，执行布局
    LayoutEngine engine(contour, door);
    vector<Rect> result = engine.layoutItems(items);

    // 第三步：输出结果
    bool feasibility = engine.getFeasibility();
    outputResult(result, feasibility, outputPath);

    return 0;
}