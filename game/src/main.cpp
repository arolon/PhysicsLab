#include "raylib.h"
#include "raymath.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
#include <vector>

const unsigned int TARGET_FPS = 60;

Vector2 windowSize = { 1200, 800 };
Vector2 launchPosition = { 150, 550 };
float launchSpeed = 480.0f;
float launchAngle = 25.0f;
float projectileMass = 2.0f;
bool launchAsAABB = true;

enum ColliderShape {
	CIRCLE,
	AABB_SHAPE
};

class Collider {
public:
	virtual ColliderShape GetShape() = 0;
	virtual void Draw() = 0;
	virtual ~Collider() = default;
};

class PhysicsBody : public Collider {
public:
	Vector2 position = { 0, 0 };
	Vector2 velocity = { 0, 0 };
	float mass = 1.0f;
	float drag = 0.05f;
	float restitution = 0.3f;
	bool isStatic = false;
	Color color = BLUE;
};

class Circle : public PhysicsBody {
public:
	float radius;

	Circle(float r) {
		radius = r;
	}

	ColliderShape GetShape() override {
		return CIRCLE;
	}

	void Draw() override {
		DrawCircleV(position, radius, color);
		DrawCircleLinesV(position, radius, BLACK);
	}
};

class AABB : public PhysicsBody {
public:
	Vector2 halfSize;

	AABB(float width, float height) {
		halfSize = { width * 0.5f, height * 0.5f };
	}

	ColliderShape GetShape() override {
		return AABB_SHAPE;
	}

	void Draw() override {
		DrawRectangleV(position - halfSize, halfSize * 2.0f, color);
		DrawRectangleLines((int)(position.x - halfSize.x), (int)(position.y - halfSize.y),
			(int)(halfSize.x * 2.0f), (int)(halfSize.y * 2.0f), BLACK);
	}
};

void ResolveImpulse(PhysicsBody* a, PhysicsBody* b, Vector2 normal, float overlap) {
	float invMassA = a->isStatic ? 0.0f : 1.0f / a->mass;
	float invMassB = b->isStatic ? 0.0f : 1.0f / b->mass;
	float invMassSum = invMassA + invMassB;
	if (invMassSum == 0.0f) return;

	// Push objects apart (static bodies get 0% so they never move)
	a->position -= normal * (overlap * (invMassA / invMassSum));
	b->position += normal * (overlap * (invMassB / invMassSum));

	Vector2 relVel = b->velocity - a->velocity;
	float velAlongNormal = Vector2DotProduct(relVel, normal);
	if (velAlongNormal < 0.0f) {
		float e = fabsf(velAlongNormal) < 15.0f ? 0.0f : fminf(a->restitution, b->restitution);
		float j = -(1.0f + e) * velAlongNormal / invMassSum;
		Vector2 impulse = normal * j;
		a->velocity -= impulse * invMassA;
		b->velocity += impulse * invMassB;

		// Simple friction along the contact surface
		Vector2 tangent = { -normal.y, normal.x };
		float velAlongTangent = Vector2DotProduct(relVel, tangent);
		float jt = -velAlongTangent / invMassSum * 0.3f;
		a->velocity -= tangent * (jt * invMassA);
		b->velocity += tangent * (jt * invMassB);
	}
}

bool ResolveCollisionCircle(Circle* a, Circle* b) {
	Vector2 diff = b->position - a->position;
	float dist = Vector2Length(diff);
	float overlap = a->radius + b->radius - dist;
	if (overlap > 0.0f && dist > 0.0001f) {
		ResolveImpulse(a, b, diff / dist, overlap);
		return true;
	}
	return false;
}

bool ResolveCollisionAABB(AABB* a, AABB* b) {
	Vector2 diff = b->position - a->position;
	float overlapX = (a->halfSize.x + b->halfSize.x) - fabsf(diff.x);
	float overlapY = (a->halfSize.y + b->halfSize.y) - fabsf(diff.y);

	if (overlapX > 0.0f && overlapY > 0.0f) {
		Vector2 normal = { 0, 0 };
		float overlap = 0.0f;

		if (overlapX < overlapY) {
			normal = diff.x < 0.0f ? Vector2{ -1, 0 } : Vector2{ 1, 0 };
			overlap = overlapX;
		}
		else {
			normal = diff.y < 0.0f ? Vector2{ 0, -1 } : Vector2{ 0, 1 };
			overlap = overlapY;
		}

		ResolveImpulse(a, b, normal, overlap);
		return true;
	}
	return false;
}

bool ResolveCollisionAABBCircle(AABB* box, Circle* circle) {
	Vector2 minB = box->position - box->halfSize;
	Vector2 maxB = box->position + box->halfSize;
	Vector2 closest = {
		Clamp(circle->position.x, minB.x, maxB.x),
		Clamp(circle->position.y, minB.y, maxB.y)
	};

	Vector2 diff = circle->position - closest;
	float dist = Vector2Length(diff);

	if (dist < circle->radius) {
		Vector2 normal = { 0, 0 };
		float overlap = 0.0f;

		if (dist > 0.0001f) {
			normal = diff / dist;
			overlap = circle->radius - dist;
		}
		else {
			Vector2 d = circle->position - box->position;
			float ox = box->halfSize.x - fabsf(d.x);
			float oy = box->halfSize.y - fabsf(d.y);
			if (ox < oy) {
				normal = d.x < 0.0f ? Vector2{ -1, 0 } : Vector2{ 1, 0 };
				overlap = ox + circle->radius;
			}
			else {
				normal = d.y < 0.0f ? Vector2{ 0, -1 } : Vector2{ 0, 1 };
				overlap = oy + circle->radius;
			}
		}

		ResolveImpulse(box, circle, normal, overlap);
		return true;
	}
	return false;
}

class PhysicsWorld {
public:
	Vector2 gravity = { 0, 200.0f };
	std::vector<PhysicsBody*> bodies;
	const float FIXED_DELTA_TIME = 1.0f / (float)TARGET_FPS;

	void Update() {
		for (int i = 0; i < bodies.size(); i++) {
			if (bodies[i]->isStatic) continue;

			bodies[i]->velocity += gravity * FIXED_DELTA_TIME;
			bodies[i]->velocity *= 1.0f - bodies[i]->drag * FIXED_DELTA_TIME;
			bodies[i]->position += bodies[i]->velocity * FIXED_DELTA_TIME;

			if (bodies[i]->position.x < -100 || bodies[i]->position.x > windowSize.x + 100 ||
				bodies[i]->position.y > windowSize.y + 100) {
				delete bodies[i];
				bodies.erase(bodies.begin() + i);
				i--;
			}
		}

		// Multiple passes so stacked AABBs feel solid
		for (int iter = 0; iter < 6; iter++) {
			for (int i = 0; i < bodies.size(); i++) {
				for (int j = i + 1; j < bodies.size(); j++) {
					PhysicsBody* a = bodies[i];
					PhysicsBody* b = bodies[j];
					ColliderShape shapeA = a->GetShape();
					ColliderShape shapeB = b->GetShape();

					if (shapeA == CIRCLE && shapeB == CIRCLE) {
						ResolveCollisionCircle(static_cast<Circle*>(a), static_cast<Circle*>(b));
					}
					else if (shapeA == AABB_SHAPE && shapeB == AABB_SHAPE) {
						ResolveCollisionAABB(static_cast<AABB*>(a), static_cast<AABB*>(b));
					}
					else if (shapeA == AABB_SHAPE && shapeB == CIRCLE) {
						ResolveCollisionAABBCircle(static_cast<AABB*>(a), static_cast<Circle*>(b));
					}
					else if (shapeA == CIRCLE && shapeB == AABB_SHAPE) {
						ResolveCollisionAABBCircle(static_cast<AABB*>(b), static_cast<Circle*>(a));
					}
				}
			}
		}
	}

	void Draw() {
		for (int i = 0; i < bodies.size(); i++) {
			bodies[i]->Draw();
		}
	}
};

PhysicsWorld world;

void BuildTower() {
	for (PhysicsBody* b : world.bodies) delete b;
	world.bodies.clear();

	AABB* base = new AABB(140.0f, 50.0f);
	base->position = { 800, 680 };
	base->isStatic = true;
	base->color = DARKGRAY;
	world.bodies.push_back(base);

	Color colors[5] = { BLUE, GREEN, YELLOW, ORANGE, PURPLE };
	for (int i = 0; i < 5; i++) {
		AABB* box = new AABB(80.0f, 50.0f);
		box->position = { 800, 630.0f - i * 50.0f };
		box->mass = 1.5f;
		box->color = colors[i];
		world.bodies.push_back(box);
	}
}

int main() {
	InitWindow((int)windowSize.x, (int)windowSize.y, "Physics-Labs");
	SetTargetFPS(TARGET_FPS);

	BuildTower();

	while (!WindowShouldClose()) {
		if (IsKeyDown(KEY_UP)) launchPosition.y -= 150.0f * GetFrameTime();
		if (IsKeyDown(KEY_DOWN)) launchPosition.y += 150.0f * GetFrameTime();
		if (IsKeyPressed(KEY_ONE)) launchAsAABB = true;
		if (IsKeyPressed(KEY_TWO)) launchAsAABB = false;
		if (IsKeyPressed(KEY_R)) BuildTower();

		Vector2 launchVel = {
			launchSpeed * cosf(launchAngle * DEG2RAD),
			launchSpeed * -sinf(launchAngle * DEG2RAD)
		};

		if (IsKeyPressed(KEY_SPACE)) {
			if (launchAsAABB) {
				AABB* proj = new AABB(45.0f, 45.0f);
				proj->position = launchPosition;
				proj->velocity = launchVel;
				proj->mass = projectileMass;
				proj->color = RED;
				world.bodies.push_back(proj);
			}
			else {
				Circle* proj = new Circle(22.0f);
				proj->position = launchPosition;
				proj->velocity = launchVel;
				proj->mass = projectileMass;
				proj->color = RED;
				world.bodies.push_back(proj);
			}
		}

		world.Update();

		BeginDrawing();
		ClearBackground(SKYBLUE);

		GuiSlider(Rectangle{ 110, 10, 220, 20 }, "Launch Speed", TextFormat("%.0f", launchSpeed), &launchSpeed, 100.0f, 800.0f);
		GuiSlider(Rectangle{ 110, 35, 220, 20 }, "Launch Angle", TextFormat("%.0f", launchAngle), &launchAngle, -45.0f, 75.0f);
		GuiSlider(Rectangle{ 110, 60, 220, 20 }, "Proj Mass", TextFormat("%.1f", projectileMass), &projectileMass, 0.5f, 15.0f);

		if (GuiButton(Rectangle{ 380, 10, 130, 25 }, "1: AABB Proj")) launchAsAABB = true;
		if (GuiButton(Rectangle{ 520, 10, 130, 25 }, "2: Sphere Proj")) launchAsAABB = false;
		if (GuiButton(Rectangle{ 660, 10, 130, 25 }, "Reset Tower (R)")) BuildTower();

		DrawText(launchAsAABB ? "Mode: AABB  (SPACE to launch, UP/DOWN to move)" : "Mode: SPHERE  (SPACE to launch, UP/DOWN to move)", 380, 45, 18, BLACK);

		// Launcher preview
		if (launchAsAABB) {
			DrawRectangleLines((int)(launchPosition.x - 22.5f), (int)(launchPosition.y - 22.5f), 45, 45, RED);
		}
		else {
			DrawCircleLinesV(launchPosition, 22.0f, RED);
		}
		DrawLineEx(launchPosition, launchPosition + launchVel * 0.25f, 2.0f, RED);

		world.Draw();

		DrawRectangle(0, 750, 1200, 50, GREEN);
		DrawText("Game Physics - Alvaro Rolon 101538323!", 10, 760, 25, RED);

		EndDrawing();
	}

	CloseWindow();
	return 0;
}
