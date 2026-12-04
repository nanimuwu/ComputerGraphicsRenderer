#include "RayTracedRenderer.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

const float pi = 3.1415926535897932384626;

enum rendererType currentRendererType = RAYTRACED;
const float lightScalar = 100.0f;
const float specularPower = 64;
const float ambient = 0.2f;
const float softShadowRadius = 0.2f;
const int lightingPoints = 30;
const int maxMirrorBounces = 4;

bool useEnvironmentMap = false;
const TextureMap &environment = TextureMap("./src/environments/environment_map.ppm");
//gonna cite my source, got the image from https://texturify.com/category/environment-panoramas.html
//specific one is from https://texturify.com/stock-photo/medieval-town-at-blue-hour-10141.html

bool animated = true;
bool flipAnimation = false;
int animationCounter = 0;  
const float sinCycle = 2.0f * pi; //2 pi is a full cycle of sin in radians

float animationPhaseX = 0.0f;
const float rateOfGyrationX = 288.0f;
const float animationAmplitudeX = 90.0f; //quarter turn
const float animationPhaseStepX = sinCycle / rateOfGyrationX; 

float animationPhaseY = 0.0f;
const float rateOfGyrationY = 72.0f;
const float animationAmplitudeY = 2.0f;
const float animationPhaseStepY = sinCycle / rateOfGyrationY; 

const glm::vec3 gravity(0.0, -0.0015, 0.0);
const float bounceCoefficient = 0.7;

bool gouraud = false;
bool phong = false;
bool hardShadows = true;
bool mirrors = false;
bool bokeh = false;
const TextureMap &bokehTemplate = TextureMap("./src/bokeh/hexagon_bokeh.ppm");

std::vector<float> bokehLoader() {
    std::vector<float> kernelValues(bokehTemplate.width*bokehTemplate.height, 0.0f);
    for (int i = 0; i < bokehTemplate.pixels.size(); i++) {
        uint32_t pixelValue = bokehTemplate.pixels[i];
        kernelValues[i] = (((pixelValue >> 16) & 0xFF) + ((pixelValue >> 8) & 0xFF) + (pixelValue & 0xFF)) / (3.0f * 255.0f); //averaged, then normalised between 0 and 1
    }
    return kernelValues;
}

float focusDistance = 10.0f; //in world z distance
float apertureRadius = 0.15f;
const float maxBlurRadius = 12.0f; //in pixels
const float highlightBoost = 20.0f;
const float infDepth = std::numeric_limits<float>::infinity();
std::vector<float> bokehKernelValues = bokehLoader();
std::vector<Colour> frameColours;
std::vector<float> zDepths;

struct vertexLighting {
    std::array<float,3> mults;
    std::array<float,3> speculars;
    bool calculated = false;
};

struct updateTerms {
    float mult;
    float specular;
    Colour colour;
};

std::vector<vertexLighting> triangleVertexLighting;
std::vector<glm::vec3> lightingSamplePoints;

void RayTracedRenderer::generateSampleLightingPoints() {
    lightingSamplePoints.clear();
    for (int i = 0; i < lightingPoints; i++) {
        float x = (std::rand() % 500 - 250);
        float z = (std::rand() % 500 - 250);
        float y = (std::rand() % 500 - 250);

        float distanceFromLight = softShadowRadius * (std::rand() % 1000) / 1000;
        glm::vec3 directionFromLight = glm::normalize(glm::vec3(x,y,z));
        glm::vec3 vectorFromLight = directionFromLight*distanceFromLight;
        lightingSamplePoints.emplace_back(lightPosition + vectorFromLight);
        i++; if (i<lightingPoints) lightingSamplePoints.emplace_back(lightPosition - vectorFromLight);
    }
}

void RayTracedRenderer::toggleAnimated(){
    animated = !animated;
    std::cout<<"Animated "<<animated<<std::endl;
}

void RayTracedRenderer::toggleEnvironment(){
    useEnvironmentMap = !useEnvironmentMap;
    std::cout<<"Environment "<<useEnvironmentMap<<std::endl;
}


void RayTracedRenderer::toggleGouraud(){
    phong = false;
    gouraud = !gouraud; 
    std::cout<<"Gouraud "<<gouraud<<std::endl;
}

void RayTracedRenderer::togglePhong(){
    gouraud = false;
    phong = !phong; 
    std::cout<<"Phong "<<phong<<std::endl;
}

void RayTracedRenderer::toggleHardShadows(){
    hardShadows = !hardShadows;
    if (!hardShadows) generateSampleLightingPoints();
    std::cout<<"Hard shadows "<<hardShadows<<std::endl;
}

void RayTracedRenderer::toggleMirrors(){
    mirrors = !mirrors;
    std::cout<<"Mirrors "<<mirrors<<std::endl;
}

void RayTracedRenderer::toggleBokeh(){
    bokeh = !bokeh;
    std::cout<<"Bokeh "<<bokeh<<std::endl;
}

void RayTracedRenderer::setRenderType(rendererType renderType) {
    currentRendererType = renderType;
    std::cout<<"Renderer "<<renderType<<std::endl;
}

void RayTracedRenderer::resetVariables() {
    Object3DRenderer::resetVariables();
    animationPhaseX = 0;
    animationPhaseY = 0;
    gouraud = false;
    phong = false;
    hardShadows = true;
    triangleVertexLighting.clear();
    useEnvironmentMap = false;
    mirrors = false;
    bokeh = false;
    currentRendererType = RASTERISED;
    std::cout << "Reset variables" << std::endl;
}

Colour getTexturePixelColour(TexturePoint t0, TexturePoint t1, TexturePoint t2, glm::vec3 barycentricCoordinate, TextureMap &tMap) {
    float u = barycentricCoordinate[1];
    float v = barycentricCoordinate[2];
    float w = 1-u-v;
    float targetX = t0.x*w + t1.x*u + t2.x*v;
    float targetY = t0.y*w + t1.y*u + t2.y*v;
    int px = glm::clamp(int(std::round(tMap.width * targetX)), 0, int(tMap.width) - 1);
    int py = glm::clamp(int(std::round(tMap.height * targetY)), 0, int(tMap.height) - 1);
    uint32_t rawColour = tMap.pixels[py * tMap.width + px];
    Colour colour = Colour(
        (rawColour>>16) & 0xFF,
        (rawColour>>8) & 0xFF,
        rawColour & 0xFF
    );
    return colour;
}

IntersectionResult RayTracedRenderer::getClosestIntersection(glm::vec3 startingPoint, glm::vec3 rayDirection){
    
    IntersectionResult output; output.targetTriangle.distanceFromCamera = infDepth;
    bool found = false;

    for (int i = 0; i<triangles.size(); i++) {
        glm::vec3 e0 = triangles[i].vertices[1] - triangles[i].vertices[0];
        glm::vec3 e1 = triangles[i].vertices[2] - triangles[i].vertices[0];
        glm::vec3 SPVector = startingPoint - triangles[i].vertices[0];
        glm::mat3 DEMatrix(-rayDirection, e0, e1);
        glm::vec3 possibleSolution = glm::inverse(DEMatrix) * SPVector; //(t,u,v) -> t is distance, u & v are barycentric coords
        
        if (((possibleSolution[1] >= 0.0) && (possibleSolution[1]  <= 1.0)) &&
            ((possibleSolution[2]  >= 0.0) && (possibleSolution[2] <= 1.0)) &&
            ((possibleSolution[1]  + possibleSolution[2]) <= 1.0) && 
            (possibleSolution[0] < output.targetTriangle.distanceFromCamera) &&
            (possibleSolution[0] > 0.001f)){
                output.targetTriangle = RayTriangleIntersection(
                            (startingPoint + possibleSolution[0]*rayDirection), 
                            possibleSolution[0],
                            triangles[i],
                            i);
                output.barycentric = possibleSolution;
                found = true;
        }
    }

    if (!found) {
        output.targetTriangle = RayTriangleIntersection(glm::vec3(0), -1, ModelTriangle(glm::vec3(0), glm::vec3(0), glm::vec3(0), Colour(0,0,0)), -1);
        output.barycentric = glm::vec3(-1,-1,-1);
    }
    return output;
}

Colour applyLighting(Colour inputColour, float mult, float specular) {
    float newRed = std::min(255.0f, mult*inputColour.red+specular);
    float newGreen = std::min(255.0f, mult*inputColour.green+specular);
    float newBlue = std::min(255.0f, mult*inputColour.blue+specular);
    return Colour(newRed, newGreen, newBlue);
}

glm::vec3 getBouncedLightDirection(glm::vec3 lightDirection, glm::vec3 normalVector) {
    return glm::normalize(glm::vec3(lightDirection - 2.0f*normalVector*(glm::dot(lightDirection, normalVector))));
}

updateTerms updateColourIntensity(Colour initialColour, float distanceToLight, glm::vec3 cameraDirection, glm::vec3 lightDirection, glm::vec3 normalVector) {
    float distMult = 1.0f/(pi*distanceToLight*distanceToLight);
    float aoi = std::max(0.0f, glm::dot(lightDirection, normalVector));
    float specularSpread = 0.0f;

    if (aoi > 0.0f) {
        glm::vec3 outgoingLight = getBouncedLightDirection(lightDirection, normalVector);
        specularSpread = std::pow(std::max(glm::dot(cameraDirection, outgoingLight), 0.0f), specularPower);
    }

    float mult = std::min(1.0f, lightScalar*distMult*aoi);
    float specular = (255*specularSpread*mult);
    Colour colour = applyLighting(initialColour, mult, specular);
    updateTerms result; result.mult = mult; result.specular = specular; result.colour = colour;
    return result;
}

void RayTracedRenderer::updateTriangleVertexInfo(RayTriangleIntersection &targetTriangle, glm::vec3 rayOrigin) {
    triangleVertexLighting[targetTriangle.triangleIndex].calculated = true;

    for (int i = 0; i < 3; i++) {
        glm::vec3 rayDirection = glm::normalize(targetTriangle.intersectedTriangle.vertices[i] - rayOrigin);
        glm::vec3 pointToLight = lightPosition - targetTriangle.intersectedTriangle.vertices[i];
        updateTerms vertexInfo = updateColourIntensity(targetTriangle.intersectedTriangle.colour, glm::length(pointToLight), glm::normalize(rayDirection), glm::normalize(pointToLight), vertexNormals[targetTriangle.triangleIndex][i]);
        triangleVertexLighting[targetTriangle.triangleIndex].mults[i] = vertexInfo.mult;
        triangleVertexLighting[targetTriangle.triangleIndex].speculars[i] = vertexInfo.specular;
    }
}

Colour getGouraudColour(vertexLighting vertexInfo, glm::vec3 barycentricCoordinates, Colour inputColour) { //
    float u = barycentricCoordinates[1];
    float v = barycentricCoordinates[2];
    float w = 1-u-v;
    float mult = vertexInfo.mults[0] * w + vertexInfo.mults[1] * u + vertexInfo.mults[2] * v;
    float specular = vertexInfo.speculars[0] * w + vertexInfo.speculars[1] * u + vertexInfo.speculars[2] * v;
    return applyLighting(inputColour, mult, specular);
}

glm::vec3 getPhongNormal(glm::mat3 &vertexNormals, glm::vec3 barycentricCoordinates) {
    float u = barycentricCoordinates[1];
    float v = barycentricCoordinates[2];
    float w = 1-u-v;
    return (glm::normalize(w*vertexNormals[0] + u *vertexNormals[1] + v *vertexNormals[2]));
}

float RayTracedRenderer::softShadowLighting(glm::vec3 targetPoint) {
    float visibleCount = 0.0f;

    for (int i = 0; i < lightingPoints; i++) {
        glm::vec3 directionToLight = lightingSamplePoints[i] - targetPoint;
        float distanceToLight = glm::length(directionToLight);
        RayTriangleIntersection targetTriangle = getClosestIntersection(targetPoint, glm::normalize(directionToLight)).targetTriangle;
        if (!(targetTriangle.triangleIndex != -1 && targetTriangle.distanceFromCamera < distanceToLight)) visibleCount++;
    }

    return visibleCount / lightingPoints;
}

Colour getEnvironmentValue(glm::vec3 normalisedRayDirection) {
    //the 0.5 below are offsets since the trig function's outputs are [-0.5, 0.5] after scaling their domains to have a range difference of 1.
    float longitude = 0.5f + std::atan2(normalisedRayDirection.x, -normalisedRayDirection.z) / (2.0f * pi);
    float latitude = 0.5f - std::asin(glm::clamp(normalisedRayDirection.y, -1.0f, 1.0f)) / pi;

    int x = glm::clamp(int(longitude * environment.width), 0, int(environment.width) - 1);
    int y = glm::clamp(int(latitude * environment.height), 0, int(environment.height) - 1);
    uint32_t colour = environment.pixels[y * environment.width + x];
    return Colour((colour >> 16) & 0xFF, 
                (colour >> 8) & 0xFF, 
                colour & 0xFF);
}

bool mirrorCheck(RayTriangleIntersection &targetTriangle, std::map<std::string, std::string> &reflectives, bool &mirrorStatus) {
    auto targetMirror = reflectives.find(targetTriangle.intersectedTriangle.colour.name);
    return ((targetMirror!=reflectives.end()) && (targetMirror->second == "mirror") && mirrorStatus);
}

void RayTracedRenderer::doAnimation() {
    int triangleIndex;

    //constant gyration about the centre
    float previousAngleX = animationAmplitudeX * std::sin(animationPhaseX); //camera movement starts in middle so sin is used
    float previousAngleY = animationAmplitudeY * (1.0f - std::cos(animationPhaseY)); //cus the camera movement starts at the bottom instead of the middle its cosine
    
    animationPhaseX += animationPhaseStepX;
    animationPhaseY += animationPhaseStepY;

    if (animationPhaseX > sinCycle) animationPhaseX -= sinCycle; //resets after a full sin cycle has finished
    if (animationPhaseY > sinCycle) animationPhaseY -= sinCycle; 

    float currentAngleX = animationAmplitudeX * std::sin(animationPhaseX);
    float currentAngleY = animationAmplitudeY * (1.0f - std::cos(animationPhaseY));
    setOrientationCentre(currentAngleX - previousAngleX, currentAngleY - previousAngleY);

    for (int objectIndex = 0; objectIndex < objectGrouper.size(); objectIndex++) {
        bool collided = false;

        if (trianglePhysicsData[objectGrouper[objectIndex][0]].hasPhysics) {
            for (int i = 0; i < objectGrouper[objectIndex].size(); i++) {
                //apply gravity to velocity
                triangleIndex = objectGrouper[objectIndex][i];
                trianglePhysicsData[triangleIndex].velocity += gravity;

                glm::vec3 &velocity = trianglePhysicsData[triangleIndex].velocity;
                //apply velocity to positions of vertices
                for (int vertexIndex = 0; vertexIndex < 3; vertexIndex++) {
                    triangles[triangleIndex].vertices[vertexIndex] += velocity;
                    //check if position collides with anything (in this it'll just be the floor)
                    //just a simple height check - if the vertex is underneath or touching the floor then it means its collided
                    if (triangles[triangleIndex].vertices[vertexIndex].y <= floorHeight) collided = true;
                }
            }

            //if collision detected then set velocity to its negative,     
            //then reapply velocity to position of all triangles to reset above the bounced surface
            if (collided) {  
                for (int i = 0; i < objectGrouper[objectIndex].size(); i++) {
                    triangleIndex = objectGrouper[objectIndex][i];
                    trianglePhysicsData[triangleIndex].velocity = -trianglePhysicsData[triangleIndex].velocity;
                    glm::vec3 &velocity = trianglePhysicsData[triangleIndex].velocity;

                    for (int vertexIndex = 0; vertexIndex < 3; vertexIndex++) {
                        triangles[triangleIndex].vertices[vertexIndex] += velocity;
                    }

                    //then apply the bounce coefficient
                    trianglePhysicsData[triangleIndex].velocity = bounceCoefficient*trianglePhysicsData[triangleIndex].velocity;
                }
            }
        }
    }
}

void RayTracedRenderer::bokehFilter(DrawingWindow &window) {
    const int windowWidth = window.width;
    const int windowHeight = window.height;
    const int roundedBlurRadius = (int)std::ceil(maxBlurRadius); //max blur can have decimals so round up for cleaner looping
    const float pixelsPerUnit = imagePlaneScaling * focalLength / focusDistance;

    //finds circle of confusion for every pixel
    std::vector<float> radiusCoC(windowWidth * windowHeight); //circle of confusion radius
    for (int i = 0; i < radiusCoC.size(); i++) {
        float z = zDepths[i];
        float distanceRatio = 1.0f;
        if (!std::isinf(z)) distanceRatio = (std::abs(z - focusDistance) / z); //distance ratio determines how much bokeh to apply; if at focusDistance the ratio is 0
        radiusCoC[i] = glm::clamp(apertureRadius * distanceRatio * pixelsPerUnit, 0.0f, maxBlurRadius);
    }

    //for each neighbour whose radius overlaps with the current pixel's radius, apply a blur
    for (int y = 0; y < windowHeight; y++) {
        for (int x = 0; x < windowWidth; x++) {
            int currentPixelIndex = y * windowWidth + x;
            float currentBokehRadius = radiusCoC[currentPixelIndex];
            float currentPixelDepth = zDepths[currentPixelIndex];
            glm::vec3 colourSum(0.0f);
            float weightSum = 0.0f;

            for (int currentPixelOffsetY = -roundedBlurRadius; currentPixelOffsetY <= roundedBlurRadius; currentPixelOffsetY++) {
                int neighbourPixelOffsetY = y + currentPixelOffsetY;
                if (neighbourPixelOffsetY < 0 || neighbourPixelOffsetY >= windowHeight) continue; //if outside the window constraints, just skip this loop
                for (int currentPixelOffsetX = -roundedBlurRadius; currentPixelOffsetX <= roundedBlurRadius; currentPixelOffsetX++) {
                    int neighbourPixelOffsetX = x + currentPixelOffsetX;
                    if (neighbourPixelOffsetX < 0 || neighbourPixelOffsetX >= windowWidth) continue; //if outside the window constraints, just skip this loop

                    int neighbourPixelIndex = neighbourPixelOffsetY * windowWidth + neighbourPixelOffsetX;
                    float neighbourBokehRadius = std::max(radiusCoC[neighbourPixelIndex], 1.0f); //minimum radius of 1 just applies a 1 pixel blur which just mean nothing happens
                    if (std::abs(currentPixelOffsetX) > neighbourBokehRadius || std::abs(currentPixelOffsetY) > neighbourBokehRadius) continue; //if the offset is outside the radius of influence, exit the loop

                    //the overlap is where the currentpixel places on the neighbour's bokeh
                    float bokehOverlapPositionX = 0.5f - 0.5f * currentPixelOffsetX / neighbourBokehRadius; 
                    float bokehOverlapPositionY = 0.5f - 0.5f * currentPixelOffsetY / neighbourBokehRadius;
                    int bokehIndexX = std::min(int(bokehTemplate.width) - 1, int((bokehOverlapPositionX * bokehTemplate.width)));
                    int bokehIndexY = std::min(int(bokehTemplate.height) - 1, int((bokehOverlapPositionY * bokehTemplate.height)));
                    float neighbourKernelBrightness = bokehKernelValues[bokehIndexY * bokehTemplate.width + bokehIndexX];
                    if (neighbourKernelBrightness <= 0.0f) continue; //exit loop if the part of the kernel is black so it doesn't affect the bokeh

                    float weight = neighbourKernelBrightness / (neighbourBokehRadius * neighbourBokehRadius); // a bigger bokeh spreads the same light over more pixels

                    //if neighbour in front then naturally blur is going to be applied to the current pixel
                    //if neighbour behind current pixel, alter how much blur is applied based on how blurry the current pixel is 
                    //lets more of the neighbour through the blurrier the current pixel is
                    if (zDepths[neighbourPixelIndex] > currentPixelDepth) weight *= std::min(1.0f, currentBokehRadius / neighbourBokehRadius);

                    glm::vec3 neighbourColour = glm::vec3(frameColours[neighbourPixelIndex].red, frameColours[neighbourPixelIndex].green, frameColours[neighbourPixelIndex].blue);
                    
                    //boost near-white pixels (brightness over 0.85) so highlights keep their hexagon shape
                    //otherwise ignore it
                    if (neighbourBokehRadius > 1.0f) { //only apply if the neighbour actually applied a bokeh
                        float brightness = (neighbourColour.x + neighbourColour.y + neighbourColour.z) / (3.0f * 255.0f);
                        neighbourColour *= 1.0f + highlightBoost * std::max(0.0f, (brightness - 0.85f) / 0.15f);
                    }
                    colourSum += weight * neighbourColour;
                    weightSum += weight;
                }
            }

            glm::vec3 out = colourSum / weightSum;
            if (weightSum <= 0.0f) out = glm::vec3(frameColours[currentPixelIndex].red, frameColours[currentPixelIndex].green, frameColours[currentPixelIndex].blue); // if nothing happened return to default
            out = glm::min(out, glm::vec3(255.0f));
            uint32_t colour = (255 << 24) + ((int)out.x << 16) + ((int)out.y << 8) + (int)out.z;
            window.setPixelColour(x, y, colour);
        }
    }
}

void RayTracedRenderer::draw(DrawingWindow &window) {
    window.clearPixels();
    if (bokeh) {
        frameColours = std::vector<Colour>(window.width*window.height, Colour(0,0,0));
        zDepths = std::vector<float>(window.width*window.height, infDepth);
    }
    if (orbit && !animated) orbitCentre();
    if (lookAt && !animated) Object3DRenderer::setOrientationCentre();
    if (animated) doAnimation();
    switch (currentRendererType) {
        case (RAYTRACED):
            if (gouraud) triangleVertexLighting.assign(triangles.size(), vertexLighting());
            for (int y = 0; y < window.height; y++) {
                for (int x = 0; x < window.width; x++) {
                    float u = (x - window.width/2.0f) / imagePlaneScaling;
                    float v = (window.height/2.0f - y) / imagePlaneScaling;

                    glm::vec3 camDir(u, v, -focalLength);
                    glm::vec3 rayDirection = glm::normalize(cameraOrientation * camDir);

                    IntersectionResult intersection = getClosestIntersection(cameraPosition, rayDirection);
                    RayTriangleIntersection targetTriangle = intersection.targetTriangle;
                    glm::vec3 targetTriangleBarycentricCoordinates = intersection.barycentric;

                    glm::vec3 initialRayDirection = rayDirection;
                    float pathLength = infDepth; if (targetTriangle.triangleIndex != -1) pathLength = targetTriangle.distanceFromCamera;
                    
                    //if hit triangle
                    if (targetTriangle.triangleIndex != -1) {
                        
                        //check for mirror
                        bool fullMirror = mirrorCheck(targetTriangle, reflectives, mirrors);
                        glm::vec3 mirrorOrigin;
                        bool reReflected(false);

                        glm::vec3 pointToLight = lightPosition - targetTriangle.intersectionPoint;
                        IntersectionResult lightIntersectionResult = getClosestIntersection(targetTriangle.intersectionPoint, glm::normalize(pointToLight));
                        RayTriangleIntersection lightIntersection = lightIntersectionResult.targetTriangle;

                        float side = 1.0f;
                        if (glm::dot(targetTriangle.intersectedTriangle.normal, rayDirection) > 0.0f) side = -1.0f;

                        if (phong) {
                            targetTriangle.intersectedTriangle.normal = side * getPhongNormal(vertexNormals[targetTriangle.triangleIndex], targetTriangleBarycentricCoordinates);
                        }

                        float preReflectSpecularLighting = updateColourIntensity(targetTriangle.intersectedTriangle.colour, glm::length(pointToLight), glm::normalize(rayDirection), glm::normalize(pointToLight), side * targetTriangle.intersectedTriangle.normal).specular;
                        
                        int bounces = 0;

                        while ((fullMirror && mirrors) && (bounces < maxMirrorBounces)) {
                            mirrorOrigin = targetTriangle.intersectionPoint;
                            if (phong) {
                                targetTriangle.intersectedTriangle.normal = getPhongNormal(vertexNormals[targetTriangle.triangleIndex], targetTriangleBarycentricCoordinates);
                            }
                            rayDirection = getBouncedLightDirection(rayDirection, targetTriangle.intersectedTriangle.normal);
                            intersection = getClosestIntersection(mirrorOrigin, rayDirection);
                            targetTriangle = intersection.targetTriangle;
                            targetTriangleBarycentricCoordinates = intersection.barycentric;
                            if (targetTriangle.triangleIndex == -1) {
                                pathLength = infDepth;
                            } else {
                                pathLength += targetTriangle.distanceFromCamera;
                            }
                            reReflected = true;
                            bounces++;
                            fullMirror = (targetTriangle.triangleIndex != -1) && mirrorCheck(targetTriangle, reflectives, mirrors);
                        }

                        if (reReflected) {
                            if (glm::dot(targetTriangle.intersectedTriangle.normal, rayDirection) > 0.0f) {
                                side = -1.0f; 
                            } else {
                                side = 1.0f;
                            }
                            if (targetTriangle.triangleIndex != -1) {
                                pointToLight = lightPosition - targetTriangle.intersectionPoint;
                                lightIntersectionResult = getClosestIntersection(targetTriangle.intersectionPoint, glm::normalize(pointToLight));
                                lightIntersection = lightIntersectionResult.targetTriangle;
                                if (phong) targetTriangle.intersectedTriangle.normal = side * getPhongNormal(vertexNormals[targetTriangle.triangleIndex], targetTriangleBarycentricCoordinates);
                            }
                        }
                    
                        //check for texture
                        std::array<TexturePoint, 3> &tP = targetTriangle.intersectedTriangle.texturePoints;
                        const TexturePoint originTexturePoint(0,0); //kinda redundant because as you can see after i can just do == 0 but this is more readable
                        if (!(tP[0].x == originTexturePoint.x && tP[0].y == originTexturePoint.y &&
                            tP[1].x == originTexturePoint.x && tP[1].y == originTexturePoint.y &&
                            tP[2].x == originTexturePoint.x && tP[2].y == originTexturePoint.y)) {
                                auto targetTexture = textures.find(targetTriangle.intersectedTriangle.colour.name);
                                if (targetTexture != textures.end()){
                                    TextureMap &map = targetTexture->second;
                                    targetTriangle.intersectedTriangle.colour = getTexturePixelColour(tP[0], tP[1], tP[2], targetTriangleBarycentricCoordinates, map); 
                            }
                        }

                        Colour minColour = Colour(
                                    ambient * targetTriangle.intersectedTriangle.colour.red,
                                    ambient * targetTriangle.intersectedTriangle.colour.green,
                                    ambient * targetTriangle.intersectedTriangle.colour.blue);
                        Colour c;
                        
                        //check again for recollision after mirroring
                        if (targetTriangle.triangleIndex == -1) {
                            if (useEnvironmentMap) {
                                c = getEnvironmentValue(rayDirection);
                                //reapplies specular lighting on mirrors
                                if (fullMirror) c = applyLighting(c, 1.0f, preReflectSpecularLighting);
                            } else {
                                c = Colour(0,0,0);
                            }
                        } else {
                            if (gouraud) {
                                if (side < 0.0f) {
                                    c = minColour;
                                } else {
                                    if (!triangleVertexLighting[targetTriangle.triangleIndex].calculated){
                                        if (!fullMirror) {
                                            updateTriangleVertexInfo(targetTriangle, cameraPosition);
                                        } else {
                                            updateTriangleVertexInfo(targetTriangle, mirrorOrigin);
                                        }
                                    } 
                                    c = getGouraudColour(triangleVertexLighting[targetTriangle.triangleIndex], targetTriangleBarycentricCoordinates, targetTriangle.intersectedTriangle.colour);
                                }
                            } else {
                                if (phong) {
                                    side = 1.0f; // since we already multiplied by side in the phong part above, we have to not flip the normal direction
                                }
                                c = updateColourIntensity(targetTriangle.intersectedTriangle.colour, glm::length(pointToLight), glm::normalize(rayDirection), glm::normalize(pointToLight), side * targetTriangle.intersectedTriangle.normal).colour;
                            }
                            
                            //reapplies specular lighting on mirrors
                            if (fullMirror) c = applyLighting(c, 1.0f, preReflectSpecularLighting);

                            //shadow applier
                            if (hardShadows) {
                                if ((lightIntersection.triangleIndex != -1) && (lightIntersection.distanceFromCamera < glm::length(pointToLight))) {
                                    c = minColour;
                                }
                            } else {
                                float shadowRatio = softShadowLighting(targetTriangle.intersectionPoint);
                                c = Colour(minColour.red + shadowRatio * (c.red - minColour.red),
                                        minColour.green + shadowRatio * (c.green - minColour.green),
                                        minColour.blue + shadowRatio * (c.blue - minColour.blue));
                            }
                        
                            //if too far away from the light source, set to ambient
                            if (glm::length(glm::vec3(c.red, c.green, c.blue)) < glm::length(glm::vec3(minColour.red, minColour.green, minColour.blue))) {
                                c = minColour;
                            }
                        }

                        uint32_t colour = (255 << 24) + (c.red << 16) + (c.green << 8) + c.blue;
                        window.setPixelColour(x, y, colour);
                        if (bokeh) frameColours[y * window.width + x] = c;
                    } else if (useEnvironmentMap) {
                        Colour c = getEnvironmentValue(rayDirection);
                        uint32_t colour = (255 << 24) + (c.red << 16) + (c.green << 8) + c.blue;
                        window.setPixelColour(x, y, colour);
                        if (bokeh) frameColours[y * window.width + x] = c;
                    }
                    if (bokeh) {
                        zDepths[y*window.width + x] = pathLength * glm::dot(initialRayDirection, -cameraOrientation[2]); //gets z component of direct distance
                    }
                }
            }
            if (bokeh) {
                bokehFilter(window);
            }
            break;

        case (WIREFRAME):
            drawRasterisedScene(window, currentRendererType);
            break;
        case (RASTERISED):
            drawRasterisedScene(window, currentRendererType);
            break;
    }
}

