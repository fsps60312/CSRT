#pragma once
#include<glm/glm.hpp>
#include<common/bvh_node.hpp>
#include<common/triangle.hpp>
#include<common/matrix_d.hpp>

#include<algorithm>
#include<vector>
#include<set>

class VisibleObject {
private:
	const bool is_leaf;
	std::vector<Triangle>triangles;
	glm::dmat4 transform = matrix::IdentityD();
protected:
public:
	void SetTransform(const glm::dmat4& t);
	std::set<VisibleObject*>children;
	VisibleObject();
	VisibleObject(const std::vector<Triangle>& triangles);
	virtual void ResetForces();
	virtual void ComputeForces();
	virtual double GetMaxSafeDt(const double max_dt)const;
	virtual void UpdateVelocity(const double secs);
	virtual void UpdatePosition(const double secs);
	virtual void PrepareRender();
	static void Delete(const VisibleObject* o);
	void Build(const glm::dmat4& transform)const;
	void Translate(const glm::dvec3& offset);
	void TranslatePrepend(const glm::dvec3& offset);
	void Rotate(const glm::dvec3& axis, const float theta);
	void RotatePrepend(const glm::dvec3& axis, const float theta);
	void Scale(const glm::dvec3& scale);
	void ScalePrepend(const glm::dvec3& scale);
};
