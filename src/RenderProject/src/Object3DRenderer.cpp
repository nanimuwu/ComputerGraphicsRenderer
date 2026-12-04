#include "Object3DRenderer.h"
#include <glm/glm.hpp>
#include <CanvasPoint.h>
#include <Colour.h>
#include <CanvasTriangle.h>
#include <algorithm>

void Object3DRenderer::resetVariables() {
    triangles.clear();
    trianglePhysicsData.clear();
    objectGrouper.clear();
    vertexNormals.clear(); 
    palette.clear();
    textures.clear();
    reflectives.clear();
    //make sure the below match the defaults
    cameraPosition = glm::vec3(0.0, 0.0, 10.0);
    imagePlaneScaling = 160; 
    focalLength = 2.0;
    cameraOrientation = glm::mat3({1,0,0}, {0,1,0}, {0,0,1});
    lightPosition = glm::vec3(0.0, 0.8, 1.7);
    vertical = glm::vec3(0.0 ,1.0 ,0.0);
    lookAtCentre = glm::vec3(0.0, 0.0, 0.0);
    lookAt = false;
    orbit = false;
}


Colour Object3DRenderer::getColour(std::ifstream &mtlFile, std::string targetColour, std::string objPath) {

	float r, g, b;
	bool found = false;
	std::string line;
	std::vector<std::string> splitOutput;

	while (!found && !mtlFile.eof()) {
		getline(mtlFile, line);
		if (line.size()>0){
			splitOutput = split(line, ' ');
			if (splitOutput[1] == targetColour){
				getline(mtlFile, line);
				splitOutput = split(line, ' ');
				r = std::stof(splitOutput[1]) * 255;
				g = std::stof(splitOutput[2]) * 255;
				b = std::stof(splitOutput[3]) * 255;
				found = true;

                getline(mtlFile, line);
                if (line.size()>0){
			        splitOutput = split(line, ' ');
                    if (splitOutput[0] == "map_Kd") {
                        int pos = objPath.find_last_of('/');
                        std::string pathOrigin = objPath.substr(0, pos+1);
                        textures.emplace(targetColour, TextureMap(pathOrigin + splitOutput[1]));
                    } else if (splitOutput[0] == "mirror") {
                        reflectives.emplace(targetColour, splitOutput[1]);
                    }
                }
			}
		}
	}
	
	if (!found) {r = 0; g = 0; b = 0;};
	mtlFile.clear();
	mtlFile.seekg(0);

	return Colour(targetColour,r,g,b);
}

void Object3DRenderer::getVertexNormals() {

    vertexNormals = {};
    std::vector<std::array<int, 3>> counts;
    for (int i = 0; i < triangles.size(); i++) {
        const glm::vec3 &n = triangles[i].normal;
        vertexNormals.emplace_back(glm::mat3({n, n, n}));
        counts.push_back({1,1,1});
    }

    //i is checker, j is checkee
    //a and b correspond
    for (int i = 0; i < triangles.size(); i++){
        for (int j = i + 1; j < triangles.size(); j++) {
            for (int a = 0; a < 3; a++) {
                for (int b = 0; b < 3; b++) {
                    if (triangles[i].vertices[a] == triangles[j].vertices[b]) {
                        if (glm::dot(triangles[i].normal, triangles[j].normal) > 0.3f) {
                            vertexNormals[i][a] += triangles[j].normal;
                            counts[i][a]++;
                            vertexNormals[j][b] += triangles[i].normal;
                            counts[j][b]++;
                        }
                    }
                }
            }
        }
    }

    for (int i = 0; i < triangles.size(); i++) {
        for (int j = 0; j < 3; j++) {
            glm::vec3 normalAverage = vertexNormals[i][j] / float(counts[i][j]);
            if (glm::length(normalAverage) > 0.0001f) { // i think this helps prevent acne? usually adding these does do the trick
                vertexNormals[i][j] = glm::normalize(normalAverage);
            } else vertexNormals[i][j] = triangles[i].normal;
        }
    }
}

void Object3DRenderer::readOBJfile(std::string objPath, float scale, glm::vec3 offset, bool hasPhysics, glm::vec3 initialVelocity) { //offset is post-scaled, world offset
	std::ifstream obj(objPath);
	std::ifstream mtl;
	std::string lineRead;

	float x, y, z;
	int v0, v1, v2, t0, t1, t2;
    physics physicsInfo; physicsInfo.hasPhysics = hasPhysics, physicsInfo.velocity = initialVelocity;
    int triangleIndex = triangles.size();
    std::vector<int> triangleGroup;

	std::vector<glm::vec3> vertices;
    std::vector<TexturePoint> textureVertices;
	Colour currentColour;

	while (getline(obj, lineRead)) {

		if (lineRead.size() > 0){

			std::vector<std::string> splitOutput = split(lineRead, ' ');

			if (splitOutput[0] == "mtllib") {
				int pos = objPath.find_last_of('/');
				std::string pathOrigin = objPath.substr(0, pos+1);
				mtl = std::ifstream(pathOrigin + splitOutput[1]);

			} else if (splitOutput[0] == "usemtl") {
                bool found (false);
                //, if in palette just add it ALSO check for texture
                for (int i = 0; i < palette.size() && !found; i++) {
                    if (palette[i].name == splitOutput[1]) {
                        currentColour = palette[i];
                        found = true;
                    }
                }
                if (!found){
				    currentColour = getColour(mtl, splitOutput[1], objPath);
                    palette.push_back(currentColour);
                }

			} else if (splitOutput[0] == "v") {
				x = std::stof(splitOutput[1]) * scale;
				y = std::stof(splitOutput[2]) * scale;
				z = std::stof(splitOutput[3]) * scale;
				vertices.push_back(glm::vec3(x,y,z)+offset);
            
            } else if (splitOutput[0] == "vt") {
                x = std::stof(splitOutput[1]);
                y = std::stof(splitOutput[2]);
                textureVertices.push_back(TexturePoint(x, y));

			} else if (splitOutput[0] == "f") { 
				// obj vertex index starts at 1
                std::vector<std::string> split0 = split(splitOutput[1], '/');
                std::vector<std::string> split1 = split(splitOutput[2], '/');
                std::vector<std::string> split2 = split(splitOutput[3], '/');

				v0 = std::stoi(split0[0]) - 1;
				v1 = std::stoi(split1[0]) - 1;
				v2 = std::stoi(split2[0]) - 1;

				ModelTriangle facet = ModelTriangle(vertices[v0], vertices[v1], vertices[v2], currentColour);
                facet.normal = glm::normalize(glm::cross((vertices[v1]-vertices[v0]), (vertices[v2]-vertices[v0])));

                if (!split0[1].empty()) {
                    t0 = std::stoi(split0[1]) - 1;
				    t1 = std::stoi(split1[1]) - 1;
				    t2 = std::stoi(split2[1]) - 1;
                    facet.texturePoints = {textureVertices[t0], textureVertices[t1], textureVertices[t2]};
                }

                triangles.push_back(facet);
                trianglePhysicsData.push_back(physicsInfo);
                triangleGroup.push_back(triangleIndex);
                triangleIndex++;
                
            } // ignores object identifier 'o', not needed in my renderer yet
		}
	}

	obj.close();
	mtl.close();

    objectGrouper.push_back(triangleGroup);
    getVertexNormals();
}

CanvasPoint Object3DRenderer::projectVertexOntoCanvasPoint(glm::vec3 cameraPosition, float focalLength, glm::vec3 vertexPosition) {
    glm::vec3 diffVector = vertexPosition - cameraPosition;
    diffVector = diffVector * cameraOrientation;
    float u = (focalLength*(diffVector.x)/(-diffVector.z));
    float v = (focalLength*(diffVector.y)/(-diffVector.z));
    return CanvasPoint(u,v,1.0/(-diffVector.z));
}

void Object3DRenderer::translateCamera(direction d) {
    glm::mat3 moveMatrix;
    switch (d) {
        case LEFT:
            cameraPosition -= 0.1f * cameraOrientation[0];
            break;
        case RIGHT:
            cameraPosition += 0.1f * cameraOrientation[0];
            break;
        case UP:
            cameraPosition -= 0.1f * cameraOrientation[1];
            break;
        case DOWN:
            cameraPosition += 0.1f * cameraOrientation[1];
            break;
        case FORWARDS:
            cameraPosition -= 0.1f * cameraOrientation[2];
            break;
        case BACKWARDS:
            cameraPosition += 0.1f * cameraOrientation[2];
            break;
        case RXP:
            moveMatrix = glm::mat3({1,0,0}, {0, glm::cos(glm::radians(2.5f)), glm::sin(glm::radians(2.5f))}, {0, -glm::sin(glm::radians(2.5f)), glm::cos(glm::radians(2.5f))});
            cameraPosition = moveMatrix*cameraPosition;
            break;
        case RYP:
            moveMatrix = glm::mat3({glm::cos(glm::radians(2.5f)),0,-glm::sin(glm::radians(2.5f))}, {0, 1, 0}, {glm::sin(glm::radians(2.5f)), 0, glm::cos(glm::radians(2.5f))});
            cameraPosition = moveMatrix*cameraPosition;
            break;
        case RXN:
            moveMatrix = glm::mat3({1,0,0}, {0, glm::cos(glm::radians(-2.5f)), glm::sin(glm::radians(-2.5f))}, {0, -glm::sin(glm::radians(-2.5f)), glm::cos(glm::radians(-2.5f))});
            cameraPosition = moveMatrix*cameraPosition;
            break;
        case RYN:
            moveMatrix = glm::mat3({glm::cos(glm::radians(-2.5f)),0,-glm::sin(glm::radians(-2.5f))}, {0, 1, 0}, {glm::sin(glm::radians(-2.5f)), 0, glm::cos(glm::radians(-2.5f))});
            cameraPosition = moveMatrix*cameraPosition;
            break;
        default:
            break;
    }
}

void Object3DRenderer::rotateCamera(direction d) {
    glm::mat3 moveMatrix;
    if (!lookAt) {
        switch (d) {
            case PLEFT: //its cameraOrientation first here because i want these rotations to be about the global origin
                moveMatrix = glm::mat3({1,0,0}, {0, glm::cos(glm::radians(2.5f)), glm::sin(glm::radians(2.5f))}, {0, -glm::sin(glm::radians(2.5f)), glm::cos(glm::radians(2.5f))});
                cameraOrientation = cameraOrientation*moveMatrix;
                break;
            case PUP:
                moveMatrix = glm::mat3({glm::cos(glm::radians(2.5f)),0,-glm::sin(glm::radians(2.5f))}, {0, 1, 0}, {glm::sin(glm::radians(2.5f)), 0, glm::cos(glm::radians(2.5f))});
                cameraOrientation = cameraOrientation*moveMatrix;
                break;
            case PRIGHT:
                moveMatrix = glm::mat3({1,0,0}, {0, glm::cos(glm::radians(-2.5f)), glm::sin(glm::radians(-2.5f))}, {0, -glm::sin(glm::radians(-2.5f)), glm::cos(glm::radians(-2.5f))});
                cameraOrientation = cameraOrientation*moveMatrix;
                break;
            case PDOWN:
                moveMatrix = glm::mat3({glm::cos(glm::radians(-2.5f)),0,-glm::sin(glm::radians(-2.5f))}, {0, 1, 0}, {glm::sin(glm::radians(-2.5f)), 0, glm::cos(glm::radians(-2.5f))});
                cameraOrientation = cameraOrientation*moveMatrix;
                break;
            default:
                break;
        }
        cameraOrientation[0] = glm::normalize(cameraOrientation[0]);
        cameraOrientation[1] = glm::normalize(cameraOrientation[1]);
        cameraOrientation[2] = glm::normalize(cameraOrientation[2]);
    }    
}
void Object3DRenderer::toggleOrbit() {
    orbit = !orbit;
}

void Object3DRenderer::orbitCentre() {
    glm::mat3 moveMatrix = glm::mat3({glm::cos(glm::radians(2.5f)),0,-glm::sin(glm::radians(2.5f))}, {0, 1, 0}, {glm::sin(glm::radians(2.5f)), 0, glm::cos(glm::radians(2.5f))});
    cameraPosition = moveMatrix*cameraPosition;
    std::cout << "Orbiting: current position " << cameraPosition.x << ", " << cameraPosition.y << ", " << cameraPosition.z << std::endl;
}

void Object3DRenderer::setLookAt(bool value, glm::vec3 targetCentre) {
    lookAt = value;
    if (value) orbit = false;
    lookAtCentre = targetCentre;
}

bool Object3DRenderer::getLookAt() {
    return lookAt;
}

void Object3DRenderer::setFloorHeight() {
    floorHeight = -std::numeric_limits<float>::infinity();
    for (const ModelTriangle &triangle : triangles) {
        if (triangle.colour.name == "Cobbles") //yeah im just using the cobbled floor in the cornell i modified to be the floor
            for (int v = 0; v < 3; v++) floorHeight = std::max(floorHeight, triangle.vertices[v].y); //just picks the highest point, the cornell box floor isnt the same height all around for some reason
    }
}

void Object3DRenderer::setOrientationCentre(float xDegrees, float yDegrees) {
    //rotate about y axis
    float xrads = glm::radians(xDegrees);
    glm::mat3 moveMatrix = glm::mat3({glm::cos(xrads),0,-glm::sin(xrads)}, {0, 1, 0}, {glm::sin(xrads), 0, glm::cos(xrads)});
    cameraPosition = moveMatrix*cameraPosition;

    cameraPosition.y += yDegrees;

    //gave up trying to make it work for rotating in all axes because its just 
    //too much work for no marks and like i could get it to work but like nah
    
    //if possible try to make it manual lookat
    //TODO: add vertical lookat too
    // actually i considered the TODO above and i came to the conlusion of hell no lmao not worth it 
    // just for the rasterised version to break 
    glm::vec3 forward = glm::normalize(cameraPosition - lookAtCentre);
    glm::vec3 right = glm::normalize(glm::cross(vertical, forward));
    glm::vec3 up = glm::normalize(glm::cross(forward, right));
    cameraOrientation = glm::mat3(right, up , forward);
}

void Object3DRenderer::drawRasterisedScene(DrawingWindow &window, rendererType renderType) {
    window.clearPixels();
    int xCameraOffset = round(window.width/2);
    int yCameraOffset = round(window.height/2);
    std::vector<std::vector<float>> zDepths (window.width, std::vector<float>(window.height,0));

    if (triangles.size() > 0) {
        if (lookAt) setOrientationCentre(false);
        for (int i = 0; i < triangles.size();i++) {
            CanvasTriangle targetTriangle;
            for (int j = 0; j <= 2; j++) {
                CanvasPoint projectedVertex = projectVertexOntoCanvasPoint(cameraPosition, focalLength, triangles[i].vertices[j]);
                glm::vec3 cameraVertex(projectedVertex.x*imagePlaneScaling+xCameraOffset, window.height-(projectedVertex.y*imagePlaneScaling+yCameraOffset), projectedVertex.depth);
                glm::vec3 targetVertex(cameraVertex);
                targetTriangle[j] = CanvasPoint(targetVertex.x, targetVertex.y, targetVertex.z);
            }
            if (renderType == RASTERISED) {
                auto targetTexture = textures.find(triangles[i].colour.name);
                if (targetTexture != textures.end()){
                    //TextureMap &map = targetTexture->second; //FIXME: doesn't work in general
                    //drawTextureTriangle(window, targetTriangle, map); //FIXME: doesn't account for depths
                    drawFilledTriangle(window, targetTriangle, triangles[i].colour, false, zDepths);
                } else {
                    drawFilledTriangle(window, targetTriangle, triangles[i].colour, false, zDepths);
                }
            } else if (renderType == WIREFRAME) {
                drawStrokedTriangle(window, targetTriangle, triangles[i].colour);
            }
        }
    }
}

void Object3DRenderer::draw(DrawingWindow &window) {
    drawRasterisedScene(window, RASTERISED);
}