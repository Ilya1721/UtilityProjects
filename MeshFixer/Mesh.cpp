#include "Mesh.h"

#include <unordered_set>

namespace
{
  glm::vec3 getHoleCenter(HalfEdge* startHalfEdge)
  {
    glm::vec3 center(0.0f);
    int halfEdgeCount = 0;
    auto currHalfEdge = startHalfEdge;
    do
    {
      center += currHalfEdge->startVertex->pos;
      ++halfEdgeCount;
      currHalfEdge = currHalfEdge->next;
    } while (currHalfEdge != startHalfEdge);
    return center / static_cast<float>(halfEdgeCount);
  }

  glm::vec3 getHoleCentroid(const std::vector<Vertex*>& vertices)
  {
    glm::vec3 centroid {};
    for (const auto& vertex : vertices)
    {
      centroid += vertex->pos;
    }
    return centroid / static_cast<float>(vertices.size());
  }

  glm::vec3 getHoleNormal(const std::vector<Vertex*>& vertices)
  {
    glm::vec3 normal {};
    for (size_t vIdx = 0; vIdx < vertices.size(); ++vIdx)
    {
      const glm::vec3& currPos = vertices[vIdx]->pos;
      const glm::vec3& nextPos = vertices[(vIdx + 1) % vertices.size()]->pos;
      normal.x += (currPos.y - nextPos.y) * (currPos.z + nextPos.z);
      normal.y += (currPos.z - nextPos.z) * (currPos.x + nextPos.x);
      normal.z += (currPos.x - nextPos.x) * (currPos.y + nextPos.y);
    }
    auto normalLength = glm::length(normal);
    return normalLength < 1e-6f ? glm::vec3(0.0f) : normal / normalLength;
  }

  glm::vec3 getPlaneU(const glm::vec3& normal)
  {
    glm::vec3 ref;
    if (std::abs(normal.x) < 0.9f)
    {
      ref = glm::vec3(1, 0, 0);
    }
    else
    {
      ref = glm::vec3(0, 1, 0);
    }
    return glm::normalize(glm::cross(normal, ref));
  }

  glm::vec3 getPlaneV(const glm::vec3& normal, const glm::vec3& u)
  {
    return glm::cross(normal, u);
  }

  std::array<std::unique_ptr<HalfEdge>, 3> createFaceHalfEdges(
    const std::array<Vertex*, 3>& vertices, Face* face
  )
  {
    std::array<std::unique_ptr<HalfEdge>, 3> halfEdges;
    for (size_t idx = 0; idx < 3; ++idx)
    {
      halfEdges[idx] = std::make_unique<HalfEdge>();
      halfEdges[idx]->face = face;
    }
    for (size_t idx = 0; idx < 3; ++idx)
    {
      auto prevIdx = idx > 0 ? idx - 1 : 2;
      auto nextIdx = (idx + 1) % 3;
      halfEdges[idx]->prev = halfEdges[prevIdx].get();
      halfEdges[idx]->next = halfEdges[nextIdx].get();
      halfEdges[idx]->startVertex = vertices[idx];
    }
    return halfEdges;
  }

  std::array<Vertex, 3> getHoleFaceVertices(
    const glm::vec3& holeCenter, HalfEdge* holeHalfEdge
  )
  {
    std::array<Vertex, 3> faceVertices;
    faceVertices[0].pos = holeCenter;
    faceVertices[1].pos = holeHalfEdge->startVertex->pos;
    faceVertices[2].pos = holeHalfEdge->next->startVertex->pos;
    auto leftEdge = holeCenter - faceVertices[1].pos;
    auto rightEdge = faceVertices[2].pos - faceVertices[1].pos;
    auto normal = glm::normalize(glm::cross(leftEdge, rightEdge));
    for (auto& vertex : faceVertices)
    {
      vertex.normal = normal;
    }
    return faceVertices;
  }

  std::array<Vertex, 3> getHoleFaceVertices(
    const Triangle& triangle
  )
  {
    std::array<Vertex, 3> faceVertices;
    faceVertices[0].pos = triangle.v1->pos;
    faceVertices[1].pos = triangle.v2->pos;
    faceVertices[2].pos = triangle.v3->pos;
    auto leftEdge = faceVertices[0].pos - faceVertices[1].pos;
    auto rightEdge = faceVertices[2].pos - faceVertices[1].pos;
    auto normal = glm::normalize(glm::cross(leftEdge, rightEdge));
    for (auto& vertex : faceVertices)
    {
      vertex.normal = normal;
    }
    return faceVertices;
  }

  std::vector<Vertex*> getHoleVertices(const HalfEdge* startHalfEdge)
  {
    std::vector<Vertex*> vertices;
    auto currHalfEdge = startHalfEdge;
    do
    {
      vertices.push_back(currHalfEdge->startVertex);
      currHalfEdge = currHalfEdge->next;
    } while (currHalfEdge != startHalfEdge);
    return vertices;
  }

  std::vector<ProjectedVertex> getProjectedVertices(const std::vector<Vertex*>& vertices)
  {
    std::vector<ProjectedVertex> projectedVertices;
    auto centroid = getHoleCentroid(vertices);
    auto normal = getHoleNormal(vertices);
    auto u = getPlaneU(normal);
    auto v = getPlaneV(normal, u);
    for (const auto& vertex : vertices)
    {
      glm::vec3 dir = vertex->pos - centroid;
      glm::vec2 projectedVertex;
      projectedVertex.x = glm::dot(dir, u);
      projectedVertex.y = glm::dot(dir, v);
      projectedVertices.push_back({projectedVertex, vertex});
    }
    return projectedVertices;
  }

  float triangleSignedArea(const std::vector<ProjectedVertex>& polygon)
  {
    float area = 0.0f;
    for (size_t vIdx = 0; vIdx < polygon.size(); ++vIdx)
    {
      const auto& currPos = polygon[vIdx].pos;
      const auto& nextPos = polygon[(vIdx + 1) % polygon.size()].pos;
      area += currPos.x * nextPos.y - nextPos.x * currPos.y;
    }
    return area * 0.5f;
  }

  float triangleCross2D(const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3)
  {
    return (p2.x - p1.x) * (p3.y - p2.y) - (p2.y - p1.y) * (p3.x - p2.x);
  }

  bool isConvex(
    const ProjectedVertex& v1,
    const ProjectedVertex& v2,
    const ProjectedVertex& v3,
    float winding
  )
  {
    auto cross = triangleCross2D(v1.pos, v2.pos, v3.pos);
    return cross * winding > 1e-6f;
  }

  bool isPointInTriangle(
    glm::vec2 center, glm::vec2 p1, glm::vec2 p2, glm::vec2 p3, float winding
  )
  {
    float c1 = triangleCross2D(p1, p2, center) * winding;
    float c2 = triangleCross2D(p2, p3, center) * winding;
    float c3 = triangleCross2D(p3, p1, center) * winding;
    return c1 >= 0.0f && c2 >= 0.0f && c3 >= 0.0f;
  }

  bool isEar(const std::vector<ProjectedVertex>& polygon, size_t vIdx, float winding)
  {
    auto verticesCount = polygon.size();
    auto prev = (vIdx + verticesCount - 1) % verticesCount;
    auto next = (vIdx + 1) % verticesCount;
    const auto& v1 = polygon[prev];
    const auto& v2 = polygon[vIdx];
    const auto& v3 = polygon[next];
    if (!isConvex(v1, v2, v3, winding))
    {
      return false;
    }
    for (size_t subVIdx = 0; subVIdx < verticesCount; ++subVIdx)
    {
      if (subVIdx == prev || subVIdx == vIdx || subVIdx == next)
      {
        continue;
      }
      if (isPointInTriangle(polygon[subVIdx].pos, v1.pos, v2.pos, v3.pos, winding))
      {
        return false;
      }
    }
    return true;
  }

  std::vector<Triangle> earClip(std::vector<ProjectedVertex> polygon)
  {
    std::vector<Triangle> triangles;
    auto area = triangleSignedArea(polygon);
    if (polygon.size() < 3 || std::abs(area) < 1e-8f)
    {
      return triangles;
    }
    auto winding = area > 0.0f ? 1.0f : -1.0f;
    while (polygon.size() > 3)
    {
      bool earFound = false;
      for (size_t vIdx = 0; vIdx < polygon.size(); ++vIdx)
      {
        if (!isEar(polygon, vIdx, winding))
        {
          continue;
        }
        size_t prev = (vIdx + polygon.size() - 1) % polygon.size();
        size_t next = (vIdx + 1) % polygon.size();
        Triangle triangle(
          polygon[prev].originalVertex, polygon[vIdx].originalVertex,
          polygon[next].originalVertex
        );
        triangles.push_back(triangle);
        polygon.erase(polygon.begin() + vIdx);
        earFound = true;
        break;
      }
      if (!earFound)
      {
        triangles.clear();
        return triangles;
      }
    }
    Triangle triangle(
      polygon[0].originalVertex, polygon[1].originalVertex, polygon[2].originalVertex
    );
    triangles.push_back(triangle);
    return triangles;
  }
}

Mesh::Mesh(const std::vector<Vertex>& vertices) : mVertices(vertices)
{
  build();
}

void Mesh::build()
{
  for (size_t vertexIdx = 0; vertexIdx < mVertices.size(); vertexIdx += 3)
  {
    createFace(vertexIdx);
  }
  connectTwins();
  connectHolesHalfEdges();
}

void Mesh::createFace(size_t startVertexIdx)
{
  auto face = std::make_unique<Face>();
  auto faceVertices = getFaceVertices(startVertexIdx);
  auto faceHalfEdges = createFaceHalfEdges(faceVertices, face.get());
  addFaceHalfEdgesStartEndPairs(faceHalfEdges);
  saveFace(std::move(face), faceHalfEdges);
}

void Mesh::saveFace(
  std::unique_ptr<Face>&& face, std::array<std::unique_ptr<HalfEdge>, 3>& faceHalfEdges
)
{
  mFaces.push_back(std::move(face));
  for (auto& faceHalfEdge : faceHalfEdges)
  {
    mHalfEdges.push_back(std::move(faceHalfEdge));
  }
}

void Mesh::addFaceHalfEdgesStartEndPairs(
  const std::array<std::unique_ptr<HalfEdge>, 3>& faceHalfEdges
)
{
  for (const auto& halfEdge : faceHalfEdges)
  {
    const auto& start = halfEdge->startVertex->pos;
    const auto& end = halfEdge->next->startVertex->pos;
    auto startEndPair = std::make_pair(start, end);
    auto mapValue = std::make_pair(startEndPair, halfEdge.get());
    mStartEndHalfEdgeMap.insert(mapValue);
  }
}

void Mesh::connectTwins()
{
  for (const auto& [startEndPair, halfEdge] : mStartEndHalfEdgeMap)
  {
    auto endStartPair = std::make_pair(startEndPair.second, startEndPair.first);
    auto mapIt = mStartEndHalfEdgeMap.find(endStartPair);
    if (mapIt == mStartEndHalfEdgeMap.end())
    {
      addHoleEdge(halfEdge);
    }
    else
    {
      const auto& [twinPair, twinHalfEdge] = *mapIt;
      halfEdge->twin = twinHalfEdge;
      twinHalfEdge->twin = halfEdge;
    }
  }
}

void Mesh::connectHolesHalfEdges()
{
  for (const auto& [endPos, halfEdge] : mEndPosHoleHalfEdgeMap)
  {
    const auto& startPos = halfEdge->startVertex->pos;
    auto prevHalfEdge = mEndPosHoleHalfEdgeMap[startPos];
    halfEdge->prev = prevHalfEdge;
    prevHalfEdge->next = halfEdge;
  }
}

void Mesh::addHoleEdge(HalfEdge* halfEdge)
{
  auto twinHalfEdge = std::make_unique<HalfEdge>();
  twinHalfEdge->startVertex = halfEdge->next->startVertex;
  halfEdge->twin = twinHalfEdge.get();
  twinHalfEdge->twin = halfEdge;
  auto mapValue = std::make_pair(halfEdge->startVertex->pos, twinHalfEdge.get());
  mEndPosHoleHalfEdgeMap.insert(mapValue);
  mHalfEdges.push_back(std::move(twinHalfEdge));
}

std::array<Vertex*, 3> Mesh::getFaceVertices(size_t startVertexIdx)
{
  std::array<Vertex*, 3> vertexPointers;
  for (size_t offsetIdx = 0; offsetIdx < 3; ++offsetIdx)
  {
    vertexPointers[offsetIdx] = &mVertices[startVertexIdx + offsetIdx];
  }
  return vertexPointers;
}

std::vector<Vertex> Mesh::fixHoles() const
{
  std::vector<Vertex> finalVertices = mVertices;
  auto holesStartHalfEdges = getHolesStartHalfEdges();
  for (const auto& halfEdge : holesStartHalfEdges)
  {
    auto startHalfEdge = halfEdge;
    auto currHalfEdge = startHalfEdge;
    do
    {
      auto holeCenter = getHoleCenter(currHalfEdge);
      auto vertices = getHoleFaceVertices(holeCenter, currHalfEdge);
      finalVertices.insert(finalVertices.end(), vertices.begin(), vertices.end());
      currHalfEdge = currHalfEdge->next;
    } while (currHalfEdge != startHalfEdge);
  }
  return finalVertices;
}

std::vector<Vertex> Mesh::fixHolesEarClipping() const
{
  std::vector<Vertex> finalVertices = mVertices;
  auto holesStartHalfEdges = getHolesStartHalfEdges();
  for (const auto& startHalfEdge : holesStartHalfEdges)
  {
    auto holeVertices = getHoleVertices(startHalfEdge);
    auto projectedVertices = getProjectedVertices(holeVertices);
    auto holeFaces = earClip(projectedVertices);
    for (const auto& face : holeFaces)
    {
      auto vertices = getHoleFaceVertices(face);
      finalVertices.insert(finalVertices.end(), vertices.begin(), vertices.end());
    }
  }
  return finalVertices;
}

std::vector<HalfEdge*> Mesh::getHolesStartHalfEdges() const
{
  std::vector<HalfEdge*> holesStartHalfEdges;
  std::unordered_set<HalfEdge*> passedHalfEdges;
  for (const auto& [endPos, halfEdge] : mEndPosHoleHalfEdgeMap)
  {
    if (passedHalfEdges.find(halfEdge) != passedHalfEdges.end())
    {
      continue;
    }
    auto startHalfEdge = halfEdge;
    auto currHalfEdge = halfEdge;
    do
    {
      passedHalfEdges.insert(currHalfEdge);
      currHalfEdge = currHalfEdge->next;
    } while (currHalfEdge != startHalfEdge);
    holesStartHalfEdges.push_back(startHalfEdge);
  }
  return holesStartHalfEdges;
}

const std::vector<Vertex>& Mesh::getVertices() const
{
  return mVertices;
}
