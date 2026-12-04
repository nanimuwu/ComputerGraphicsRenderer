#pragma once
#include "RasterisedRenderer.h"
#include <TextureMap.h>
#include <map>

//remember, our backwards is forwards and that means a +z.
enum direction {LEFT, RIGHT, UP, DOWN, FORWARDS, BACKWARDS, RXP, RYP, RXN, RYN, PLEFT, PRIGHT, PUP, PDOWN};
enum rendererType {WIREFRAME, RASTERISED, RAYTRACED};

struct physics {
   bool hasPhysics;
   glm::vec3 velocity;
};


class Object3DRenderer: public RasterisedRenderer {
   protected:
      std::vector<ModelTriangle> triangles;
      std::vector<physics> trianglePhysicsData;
      std::vector<std::vector<int>> objectGrouper;
      float floorHeight;
      // each column corresponds to the matching vertex in order in the triangle
      std::vector<glm::mat3> vertexNormals; 
      std::vector<Colour> palette;
      std::map<std::string, TextureMap> textures;
      std::map<std::string, std::string> reflectives;
      glm::vec3 cameraPosition = glm::vec3(0.0, 0.0, 10.0);
      float imagePlaneScaling = 160; 
      float focalLength = 2.0;
      glm::mat3 cameraOrientation = glm::mat3({1,0,0}, {0,1,0}, {0,0,1});
      glm::vec3 lightPosition = glm::vec3(0.0, 0.8, 0.0);
      glm::vec3 vertical = glm::vec3(0.0 ,1.0 ,0.0);
      glm::vec3 lookAtCentre = glm::vec3(0.0, 0.0, 0.0);
      bool orbit = false;
      bool lookAt = false;
      void orbitCentre();
      void setOrientationCentre(float xDegrees = 2.5f, float yDegrees = 0.0f);
   public:
      void draw(DrawingWindow &window) override;
      void drawRasterisedScene(DrawingWindow &window, rendererType renderType);
      void readOBJfile(std::string objPath, float scale, glm::vec3 offset, bool fallingPhysics, glm::vec3 initialVelocity);
      void translateCamera(direction d);
      void rotateCamera(direction d);
      void toggleOrbit();
      void setLookAt(bool value, glm::vec3 targetCentre);
      bool getLookAt();
      void resetVariables();
      void setFloorHeight();
   private:
      Colour getColour(std::ifstream &mtlFile, std::string targetColour, std::string objPath);
      void getVertexNormals();
      CanvasPoint projectVertexOntoCanvasPoint(glm::vec3 cameraPosition, float focalLength, glm::vec3 vertexPosition);
};
